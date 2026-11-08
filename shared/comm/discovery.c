/**
 * @file discovery.c
 * @brief Implementation of bit-search discovery and address assignment (see
 *        discovery.h).
 *
 * @req COM-T-001
 * @req COM-T-002
 * @req COM-T-007
 */

#include "shared/comm/discovery.h"

#include <string.h>

#include "shared/comm/link.h"

/** @brief Recursive discovery state. */
typedef struct {
    irr_discovery_device_t *devices;
    uint8_t count;
    uint8_t next_addr;
    uint8_t duplicate_count;
} search_ctx_t;

/**
 * @brief Partition indices [lo, hi) by the given serial bit (0-branch first).
 * @param serials  Serial array.
 * @param idx      Index array to partition in place.
 * @param lo       First index.
 * @param hi       One past the last index.
 * @param bit      Bit mask to test.
 * @return         First index of the 1-branch.
 */
static uint8_t partition(uint32_t *serials, uint8_t *idx, uint8_t lo, uint8_t hi,
                         uint32_t bit)
{
    uint8_t i = lo;
    for (uint8_t k = lo; k < hi; k++) {
        if ((serials[idx[k]] & bit) == 0u) {
            uint8_t t = idx[i];
            idx[i] = idx[k];
            idx[k] = t;
            i++;
        }
    }
    return i; /* first index of the 1-branch */
}

/**
 * @brief Assign addresses to one range of the serial trie, recursing per bit.
 * @param ctx      Discovery state.
 * @param serials  Serial array.
 * @param idx      Index range.
 * @param lo       First index.
 * @param hi       One past the last index.
 * @param bit      Current bit mask.
 */
static void assign_range(search_ctx_t *ctx, uint32_t *serials, uint8_t *idx,
                         uint8_t lo, uint8_t hi, uint32_t bit)
{
    if (lo >= hi) {
        return;
    }
    if (hi - lo == 1u) {
        ctx->devices[idx[lo]].addr = ctx->next_addr;
        ctx->next_addr = (uint8_t)(ctx->next_addr + 1u);
        return;
    }
    if (bit == 0u) {
        /* Remaining serials are identical: first is unique, rest duplicate. */
        ctx->devices[idx[lo]].addr = ctx->next_addr;
        ctx->next_addr = (uint8_t)(ctx->next_addr + 1u);
        for (uint8_t k = (uint8_t)(lo + 1u); k < hi; k++) {
            ctx->devices[idx[k]].duplicate = true;
            ctx->duplicate_count++;
        }
        return;
    }

    uint8_t mid = partition(serials, idx, lo, hi, bit);
    assign_range(ctx, serials, idx, lo, mid, bit >> 1u);
    assign_range(ctx, serials, idx, mid, hi, bit >> 1u);
}

/** @brief Assign unique deterministic addresses to devices in place. */
irr_discovery_result_t irr_discovery_assign(irr_discovery_device_t *devices,
                                            uint8_t count)
{
    irr_discovery_result_t result;
    memset(&result, 0, sizeof(result));

    if (count > IRR_DISCOVERY_MAX_DEVICES) {
        result.status = IRR_DISCOVERY_ERR_TOO_MANY;
        return result;
    }

    for (uint8_t i = 0; i < count; i++) {
        devices[i].addr = 0;
        devices[i].duplicate = false;
    }

    uint32_t serials[IRR_DISCOVERY_MAX_DEVICES];
    uint8_t idx[IRR_DISCOVERY_MAX_DEVICES];
    for (uint8_t i = 0; i < count; i++) {
        serials[i] = devices[i].serial;
        idx[i] = i;
    }

    search_ctx_t ctx;
    ctx.devices = devices;
    ctx.count = count;
    ctx.next_addr = IRR_LINK_ADDR_MIN;
    ctx.duplicate_count = 0;

    assign_range(&ctx, serials, idx, 0, count, 0x80000000u);

    result.assigned = (uint8_t)(ctx.next_addr - IRR_LINK_ADDR_MIN);
    result.duplicate_count = ctx.duplicate_count;
    result.status = ctx.duplicate_count > 0 ? IRR_DISCOVERY_ERR_DUPLICATE
                                            : IRR_DISCOVERY_OK;
    return result;
}
