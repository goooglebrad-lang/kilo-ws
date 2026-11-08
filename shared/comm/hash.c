/**
 * @file hash.c
 * @brief Implementation of the CRC-32 content hash (see hash.h).
 */
// REQ: SYS-T-012

#include "shared/comm/hash.h"

/** @brief Initialise a streaming CRC-32 context. */
void irr_hash_init(irr_hash_ctx_t *c)
{
    c->state = 0xFFFFFFFFu;
}

/** @brief Feed bytes into a streaming CRC-32 hash. */
void irr_hash_update(irr_hash_ctx_t *c, const uint8_t *data, size_t len)
{
    uint32_t crc = c->state;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (uint32_t b = 0; b < 8u; b++) {
            if ((crc & 1u) != 0u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    c->state = crc;
}

/** @brief Finalise a streaming CRC-32 hash. */
uint32_t irr_hash_final(const irr_hash_ctx_t *c)
{
    return ~c->state;
}

/** @brief One-shot CRC-32 hash of a buffer. */
uint32_t irr_crc32(const uint8_t *data, size_t len)
{
    irr_hash_ctx_t c;
    irr_hash_init(&c);
    irr_hash_update(&c, data, len);
    return irr_hash_final(&c);
}

/** @brief Target self-check against the canonical CRC-32 check value. */
int irr_hash_selfcheck(void)
{
    const uint8_t msg[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    return (irr_crc32(msg, sizeof(msg)) == 0xCBF43926u) ? 0 : 1;
}
