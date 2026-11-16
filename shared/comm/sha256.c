/** @file sha256.c
 * @brief SHA-256, explicit big-endian words and FIPS 180-4 round functions.
 * @req SYS-T-005
 */
#include "shared/comm/sha256.h"
#include <string.h>

#define SHA_TAG UINT32_C(0x53483236)
#define SHA_MAX_BYTES (UINT64_MAX / 8u)

static uint32_t rotate(uint32_t word, unsigned bits)
{
    return (word >> bits) | (word << (32u - bits));
}

static void compress(irr_sha256_ctx_t *ctx)
{
    static const uint32_t constants[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t words[64];
    for (unsigned i = 0; i < 16; ++i) {
        const uint8_t *p = ctx->block + i * 4u;
        words[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                   ((uint32_t)p[2] << 8) | p[3];
    }
    for (unsigned i = 16; i < 64; ++i) {
        uint32_t low = rotate(words[i - 15], 7) ^ rotate(words[i - 15], 18) ^ (words[i - 15] >> 3);
        uint32_t high = rotate(words[i - 2], 17) ^ rotate(words[i - 2], 19) ^ (words[i - 2] >> 10);
        words[i] = words[i - 16] + low + words[i - 7] + high;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (unsigned i = 0; i < 64; ++i) {
        uint32_t sum1 = rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25);
        uint32_t choose = (e & f) ^ (~e & g);
        uint32_t first = h + sum1 + choose + constants[i] + words[i];
        uint32_t sum0 = rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t second = sum0 + majority;
        h = g; g = f; f = e; e = d + first;
        d = c; c = b; b = a; a = first + second;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

bool irr_sha256_init(irr_sha256_ctx_t *ctx)
{
    if (ctx == NULL) return false;
    memset(ctx, 0, sizeof(*ctx));
    const uint32_t initial[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    memcpy(ctx->state, initial, sizeof(initial));
    ctx->tag = SHA_TAG;
    return true;
}

static bool valid(const irr_sha256_ctx_t *ctx)
{
    return ctx != NULL && ctx->tag == SHA_TAG && !ctx->failed && ctx->used < 64u &&
           ctx->bytes <= SHA_MAX_BYTES && ctx->used == ctx->bytes % 64u;
}

bool irr_sha256_update(irr_sha256_ctx_t *ctx, const void *data, size_t length)
{
    if (!valid(ctx)) return false;
    if ((data == NULL && length != 0u) || length > SHA_MAX_BYTES - ctx->bytes) {
        ctx->failed = true;
        return false;
    }
    const uint8_t *bytes = data;
    ctx->bytes += length;
    while (length != 0u) {
        size_t take = 64u - ctx->used;
        if (take > length) take = length;
        memcpy(ctx->block + ctx->used, bytes, take);
        ctx->used = (uint8_t)(ctx->used + take);
        bytes += take; length -= take;
        if (ctx->used == 64u) { compress(ctx); ctx->used = 0; }
    }
    return true;
}

bool irr_sha256_final(const irr_sha256_ctx_t *ctx, uint8_t out[IRR_SHA256_BYTES])
{
    if (!valid(ctx) || out == NULL) return false;
    irr_sha256_ctx_t final = *ctx;
    final.block[final.used++] = 0x80u;
    if (final.used > 56u) {
        memset(final.block + final.used, 0, 64u - final.used);
        compress(&final); final.used = 0;
    }
    memset(final.block + final.used, 0, 56u - final.used);
    uint64_t bits = ctx->bytes * 8u;
    for (unsigned i = 0; i < 8; ++i) final.block[63u - i] = (uint8_t)(bits >> (8u * i));
    compress(&final);
    uint8_t digest[IRR_SHA256_BYTES];
    for (unsigned i = 0; i < 8; ++i) {
        digest[i * 4u] = (uint8_t)(final.state[i] >> 24);
        digest[i * 4u + 1u] = (uint8_t)(final.state[i] >> 16);
        digest[i * 4u + 2u] = (uint8_t)(final.state[i] >> 8);
        digest[i * 4u + 3u] = (uint8_t)final.state[i];
    }
    memcpy(out, digest, sizeof(digest));
    return true;
}

bool irr_sha256(const void *data, size_t length, uint8_t out[IRR_SHA256_BYTES])
{
    irr_sha256_ctx_t ctx;
    return irr_sha256_init(&ctx) && irr_sha256_update(&ctx, data, length) && irr_sha256_final(&ctx, out);
}
