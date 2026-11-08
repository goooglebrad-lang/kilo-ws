/**
 * @file history.c
 * @brief Implementation of the bounded ring history store (see history.h).
 *
 * @req FLS-T-008
 */

#include "shared/data/history.h"

#include <stdbool.h>
#include <string.h>

#include "shared/comm/crc24.h"

/**
 * @brief Media offset of a ring slot.
 * @param h     History.
 * @param slot  Slot index.
 * @return      Byte offset.
 */
static uint32_t slot_off(const irr_history_t *h, uint32_t slot)
{
    return h->base_off + slot * IRR_HISTORY_ENTRY_SIZE;
}

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/** @brief Store a little-endian signed 64-bit value. */
static void put_i64(uint8_t *p, int64_t v)
{
    put_u32(p, (uint32_t)((uint64_t)v & 0xFFFFFFFFu));
    put_u32(p + 4, (uint32_t)((uint64_t)v >> 32));
}

/** @brief Load a little-endian signed 64-bit value. */
static int64_t get_i64(const uint8_t *p)
{
    uint64_t v = (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
    return (int64_t)v;
}

/** @brief Store a little-endian signed 32-bit value. */
static void put_i32(uint8_t *p, int32_t v)
{
    put_u32(p, (uint32_t)v);
}

/** @brief Load a little-endian signed 32-bit value. */
static int32_t get_i32(const uint8_t *p)
{
    return (int32_t)get_u32(p);
}

/** @brief Test whether a slot is fully erased (0xFF). */
static bool slot_is_erased(const uint8_t *buf)
{
    for (uint32_t i = 0; i < IRR_HISTORY_ENTRY_SIZE; i++) {
        if (buf[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Decode and CRC-check one slot.
 * @param buf  Encoded slot.
 * @param out  Receives the sample.
 * @return     @ref IRR_HISTORY_OK, ERR_RANGE (erased) or ERR_MEDIA (corrupt).
 */
static int decode_slot(const uint8_t *buf, irr_history_sample_t *out)
{
    if (slot_is_erased(buf)) {
        return IRR_HISTORY_ERR_RANGE; /* unused, not an error to read */
    }
    uint32_t expected = ((uint32_t)buf[18] << 16) | ((uint32_t)buf[19] << 8) |
                        (uint32_t)buf[20];
    if (irr_crc24(buf, 18u) != expected) {
        return IRR_HISTORY_ERR_MEDIA; /* torn / bit rot */
    }
    out->seq = get_u32(buf);
    if (out->seq == 0u) {
        return IRR_HISTORY_ERR_MEDIA;
    }
    out->channel = buf[4];
    out->flags = buf[5];
    out->ts_epoch = get_i64(&buf[6]);
    out->value = get_i32(&buf[14]);
    return IRR_HISTORY_OK;
}

/** @brief Bind a history ring to a media region. */
void irr_history_init(irr_history_t *h, irr_media_t *media, uint32_t base_off,
                      uint32_t slot_count)
{
    h->media = media;
    h->base_off = base_off;
    h->slot_count = slot_count;
    h->head = 0;
    h->next_seq = 1;
    h->count = 0;
    h->evicted = 0;
    h->gaps = 0;
    h->wrapped = false;
}

/** @brief Recover the ring from the medium, preserving gap visibility. */
uint32_t irr_history_recover(irr_history_t *h)
{
    uint8_t buf[IRR_HISTORY_ENTRY_SIZE];
    uint32_t count = 0;
    uint32_t gaps = 0;
    uint32_t min_seq = UINT32_MAX;
    uint32_t max_seq = 0;
    uint32_t max_slot = 0;
    bool have = false;

    for (uint32_t i = 0; i < h->slot_count; i++) {
        if (irr_media_read(h->media, slot_off(h, i), buf, IRR_HISTORY_ENTRY_SIZE) !=
            IRR_MEDIA_OK) {
            gaps++; /* unreadable medium -> visible gap */
            continue;
        }
        if (slot_is_erased(buf)) {
            continue; /* never written, not a gap */
        }
        irr_history_sample_t s;
        if (decode_slot(buf, &s) != IRR_HISTORY_OK) {
            gaps++; /* corrupted slot -> visible gap */
            continue;
        }
        count++;
        if (s.seq < min_seq) {
            min_seq = s.seq;
        }
        if (s.seq > max_seq) {
            max_seq = s.seq;
            max_slot = i;
        }
        have = true;
    }

    h->count = count;
    h->gaps = gaps;
    if (!have) {
        h->next_seq = 1;
        h->head = 0;
        h->evicted = 0;
        return 0;
    }

    h->next_seq = max_seq + 1u;
    h->head = (max_slot + 1u) % h->slot_count;
    /* Sequences below the oldest retained sample were evicted (or never
     * written); the lower bound of what remains is min_seq. */
    h->evicted = (min_seq == 0u) ? 0u : min_seq - 1u;
    /* A wrapped ring is signalled by any eviction, not by count == slot_count:
     * corruption can reduce the valid count below capacity (F18). */
    h->wrapped = (h->evicted > 0u) || (max_seq > h->slot_count);
    return count;
}

/** @brief Append a sample, evicting or repairing the target slot. */
int irr_history_append(irr_history_t *h, uint8_t channel, uint8_t flags,
                       int64_t ts_epoch, int32_t value)
{
    if (h->slot_count == 0u) {
        return IRR_HISTORY_ERR_RANGE;
    }

    uint8_t buf[IRR_HISTORY_ENTRY_SIZE];
    uint32_t off = slot_off(h, h->head);

    /* Determine the prior occupancy of the target slot. */
    bool evict = false;
    bool repair = false;
    if (irr_media_read(h->media, off, buf, IRR_HISTORY_ENTRY_SIZE) == IRR_MEDIA_OK) {
        if (!slot_is_erased(buf)) {
            irr_history_sample_t prior;
            if (decode_slot(buf, &prior) == IRR_HISTORY_OK) {
                evict = true; /* overwriting a valid sample -> eviction */
            } else {
                repair = true; /* overwriting a corrupted slot -> heals a gap */
            }
        }
    }

    /* Encode the new sample. */
    put_u32(buf, h->next_seq);
    buf[4] = channel;
    buf[5] = flags;
    put_i64(&buf[6], ts_epoch);
    put_i32(&buf[14], value);
    uint32_t crc = irr_crc24(buf, 18u);
    buf[18] = (uint8_t)((crc >> 16) & 0xFFu);
    buf[19] = (uint8_t)((crc >> 8) & 0xFFu);
    buf[20] = (uint8_t)(crc & 0xFFu);
    buf[21] = 0xFFu;
    buf[22] = 0xFFu;
    buf[23] = 0xFFu;

    if (irr_media_erase(h->media, off, IRR_HISTORY_ENTRY_SIZE) != IRR_MEDIA_OK) {
        h->gaps++; /* lost append: medium unavailable -> gap visible now */
        return IRR_HISTORY_ERR_MEDIA;
    }
    if (irr_media_write(h->media, off, buf, IRR_HISTORY_ENTRY_SIZE) != IRR_MEDIA_OK) {
        h->gaps++;
        return IRR_HISTORY_ERR_MEDIA;
    }

    if (evict) {
        h->evicted++;
        h->wrapped = true;
    } else if (repair) {
        if (h->gaps > 0u) {
            h->gaps--;
        }
        h->count++;
    } else {
        h->count++;
    }

    h->next_seq++;
    h->head = (h->head + 1u) % h->slot_count;
    return IRR_HISTORY_OK;
}

/** @brief Physical slot holding the oldest retained sample. */
uint32_t irr_history_oldest_slot(const irr_history_t *h)
{
    if (h->count == 0u) {
        return 0;
    }
    /* A wrapped ring's oldest slot is the next-write head; a non-wrapped ring
     * starts at slot 0. Do not infer wrap from count == slot_count, which is
     * wrong after corruption (F18). */
    return h->wrapped ? h->head : 0u;
}

/** @brief Read and validate a physical slot. */
int irr_history_read_physical(const irr_history_t *h, uint32_t slot,
                              irr_history_sample_t *out)
{
    if (slot >= h->slot_count) {
        return IRR_HISTORY_ERR_RANGE;
    }
    uint8_t buf[IRR_HISTORY_ENTRY_SIZE];
    if (irr_media_read(h->media, slot_off(h, slot), buf, IRR_HISTORY_ENTRY_SIZE) !=
        IRR_MEDIA_OK) {
        return IRR_HISTORY_ERR_MEDIA;
    }
    if (slot_is_erased(buf)) {
        return IRR_HISTORY_ERR_RANGE;
    }
    return decode_slot(buf, out);
}

/** @brief Read the index-th sample (0 = oldest retained). */
int irr_history_sample(const irr_history_t *h, uint32_t index,
                       irr_history_sample_t *out)
{
    if (index >= h->count) {
        return IRR_HISTORY_ERR_RANGE;
    }
    uint32_t oldest = irr_history_oldest_slot(h);
    return irr_history_read_physical(h, (oldest + index) % h->slot_count, out);
}

/** @brief Number of valid retained samples. */
uint32_t irr_history_count(const irr_history_t *h)
{
    return h->count;
}

/** @brief Ring capacity in samples. */
uint32_t irr_history_capacity(const irr_history_t *h)
{
    return h->slot_count;
}

/** @brief Number of samples evicted by ring wrap. */
uint32_t irr_history_evicted(const irr_history_t *h)
{
    return h->evicted;
}

/** @brief Number of corrupted/unreadable slots or lost appends. */
uint32_t irr_history_gaps(const irr_history_t *h)
{
    return h->gaps;
}

/** @brief Target self-check: append, reboot recovery and sample access. */
int irr_history_selfcheck(void)
{
    static uint8_t backing[8u * IRR_HISTORY_ENTRY_SIZE];
    irr_media_t media;
    irr_history_t h;

    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_history_init(&h, &media, 0, 8u);

    if (irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY,
                           IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID,
                           1000, 42) != IRR_HISTORY_OK) {
        return 1;
    }
    if (irr_history_append(&h, IRR_HISTORY_CH_TELEMETRY,
                           IRR_HISTORY_FLAG_TIME_VALID | IRR_HISTORY_FLAG_SAMPLE_VALID,
                           1001, 43) != IRR_HISTORY_OK) {
        return 1;
    }

    irr_history_t h2;
    irr_history_init(&h2, &media, 0, 8u);
    if (irr_history_recover(&h2) != 2u) {
        return 1;
    }

    irr_history_sample_t s;
    if (irr_history_sample(&h2, 1u, &s) != IRR_HISTORY_OK) {
        return 1;
    }
    return (s.value == 43) ? 0 : 1;
}
