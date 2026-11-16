#ifndef IRR_SHARED_COMM_SHA256_H
#define IRR_SHARED_COMM_SHA256_H

/** @file sha256.h
 * @brief Portable bounded streaming SHA-256 for canonical checkpoint identity.
 * A digest detects changed content; it is not a signature or authentication.
 * @req SYS-T-005
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_SHA256_BYTES 32u

typedef struct {
    uint32_t state[8];
    uint64_t bytes;
    uint32_t tag;
    uint8_t block[64];
    uint8_t used;
    bool failed;
} irr_sha256_ctx_t;

bool irr_sha256_init(irr_sha256_ctx_t *ctx);
/** NULL data is allowed only for zero length. Invalid updates poison the context. */
bool irr_sha256_update(irr_sha256_ctx_t *ctx, const void *data, size_t length);
/** Non-mutating finalization; failure leaves the output unchanged. */
bool irr_sha256_final(const irr_sha256_ctx_t *ctx, uint8_t out[IRR_SHA256_BYTES]);
bool irr_sha256(const void *data, size_t length, uint8_t out[IRR_SHA256_BYTES]);

#ifdef __cplusplus
}
#endif
#endif
