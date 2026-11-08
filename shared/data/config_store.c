/**
 * @file config_store.c
 * @brief Implementation of the two-slot configuration store (see config_store.h).
 *
 * @req FLS-T-002
 */

#include "shared/data/config_store.h"

#include <string.h>

#include "shared/data/record.h"

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/**
 * @brief Media offset of a configuration slot.
 * @param cs    Store.
 * @param slot  Slot index (0 = A, otherwise B).
 * @return      Byte offset.
 */
static uint32_t slot_off(const irr_config_store_t *cs, int slot)
{
    return slot == 0 ? cs->slot_a_off : cs->slot_b_off;
}

/** @brief Decoded slot record payload: [counter u32][user config]. */
typedef struct {
    uint16_t version;
    uint32_t counter;
    uint8_t data[IRR_CONFIG_MAX_SIZE];
    uint8_t len;
} slot_payload_t;

/** @brief Bind a configuration store to two media slots. */
void irr_config_store_init(irr_config_store_t *cs, irr_media_t *media,
                           uint32_t slot_a_off, uint32_t slot_b_off)
{
    cs->media = media;
    cs->slot_a_off = slot_a_off;
    cs->slot_b_off = slot_b_off;
    cs->last_commit = 0;
    cs->active_slot = -1;
}

/**
 * @brief Decode and CRC-check one configuration slot.
 * @param cs    Store.
 * @param slot  Slot index.
 * @param out   Receives the decoded payload.
 * @return      0 on success, -1 when the slot is invalid.
 */
static int decode_slot(const irr_config_store_t *cs, int slot, slot_payload_t *out)
{
    uint8_t scratch[IRR_CONFIG_SLOT_SIZE];
    if (irr_media_read(cs->media, slot_off(cs, slot), scratch, sizeof(scratch)) !=
        IRR_MEDIA_OK) {
        return -1;
    }

    uint16_t version = 0;
    uint8_t payload[IRR_RECORD_MAX_PAYLOAD];
    uint16_t plen = 0;
    if (irr_record_decode(scratch, sizeof(scratch), &version, payload,
                          sizeof(payload), &plen) != IRR_RECORD_OK) {
        return -1;
    }
    if (plen < 4u) {
        return -1;
    }

    out->version = version;
    out->counter = get_u32(payload);
    out->len = (uint8_t)(plen - 4u);
    if (out->len > IRR_CONFIG_MAX_SIZE) {
        return -1;
    }
    memcpy(out->data, &payload[4], out->len);
    return 0;
}

/** @brief Recover the valid slot with the highest commit counter. */
int irr_config_store_recover(irr_config_store_t *cs)
{
    cs->active_slot = -1;
    cs->last_commit = 0;

    uint32_t best = 0;
    for (int slot = 0; slot < 2; slot++) {
        slot_payload_t p;
        if (decode_slot(cs, slot, &p) != 0) {
            continue;
        }
        if (p.counter > best) {
            best = p.counter;
            cs->active_slot = slot;
        }
    }

    if (cs->active_slot < 0) {
        return -1;
    }
    cs->last_commit = best;
    return 0;
}

/** @brief Commit a new configuration to the inactive slot. */
int irr_config_store_commit(irr_config_store_t *cs, uint16_t version,
                            const uint8_t *data, uint16_t len)
{
    if (len > IRR_CONFIG_MAX_SIZE) {
        return -1;
    }

    uint32_t new_counter = cs->last_commit + 1u;
    uint8_t payload[IRR_RECORD_MAX_PAYLOAD];
    put_u32(payload, new_counter);
    if (len != 0u) {
        memcpy(&payload[4], data, len);
    }
    uint16_t plen = (uint16_t)(4u + len);

    uint8_t record_buf[IRR_RECORD_MAX_SIZE];
    size_t record_len = 0;
    if (irr_record_encode(version, payload, plen, record_buf, sizeof(record_buf),
                          &record_len) != IRR_RECORD_OK) {
        return -1;
    }

    int inactive = (cs->active_slot == 0) ? 1 : 0;
    uint32_t off = slot_off(cs, inactive);

    if (irr_media_erase(cs->media, off, IRR_CONFIG_SLOT_SIZE) != IRR_MEDIA_OK) {
        return -1;
    }
    if (irr_media_write(cs->media, off, record_buf, (uint32_t)record_len) !=
        IRR_MEDIA_OK) {
        return -1;
    }

    cs->last_commit = new_counter;
    cs->active_slot = inactive;
    return 0;
}

/** @brief Load the active configuration. */
int irr_config_store_load(irr_config_store_t *cs, uint16_t *version,
                          uint8_t *data, size_t data_size, uint16_t *len)
{
    if (cs->active_slot < 0) {
        return -1;
    }
    slot_payload_t p;
    if (decode_slot(cs, cs->active_slot, &p) != 0) {
        return -1;
    }
    if ((size_t)p.len > data_size) {
        return -1;
    }
    if (p.len != 0u) {
        memcpy(data, p.data, p.len);
    }
    if (len != NULL) {
        *len = p.len;
    }
    if (version != NULL) {
        *version = p.version;
    }
    return 0;
}
