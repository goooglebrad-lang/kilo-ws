/**
 * @file journal.c
 * @brief Implementation of the bounded append-only journal (see journal.h).
 *
 * @req SYS-T-003
 * @req SYS-T-005
 * @req FLS-T-010
 */

#include "shared/control/journal.h"

#include <string.h>

#include "shared/comm/crc24.h"

/**
 * @brief Store a little-endian 16-bit value.
 * @param p  Destination.
 * @param v  Value.
 */
static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

/**
 * @brief Load a little-endian 16-bit value.
 * @param p  Source.
 * @return   Value.
 */
static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

/**
 * @brief Store a little-endian 64-bit value.
 * @param p  Destination.
 * @param v  Value.
 */
static void put_u64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
}

/**
 * @brief Load a little-endian 64-bit value.
 * @param p  Source.
 * @return   Value.
 */
static uint64_t get_u64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | p[i];
    }
    return v;
}

/**
 * @brief Test whether a byte range is fully erased (0xFF).
 * @param p  Bytes.
 * @param n  Byte count.
 * @return   true when every byte is 0xFF.
 */
static bool slot_is_erased(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        if (p[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}

/** @brief Encode one framed record (header, payload, CRC-24). */
uint32_t irr_journal_encode(uint8_t *out, uint32_t out_cap, uint64_t seq,
                            uint8_t kind, const uint8_t *payload,
                            uint8_t payload_len)
{
    if (out == NULL || seq == 0u || seq == UINT64_MAX ||
        kind > IRR_JOURNAL_KIND_MAX || payload_len > IRR_JOURNAL_MAX_PAYLOAD ||
        (payload_len != 0u && payload == NULL)) {
        return 0u;
    }
    uint32_t total = IRR_JOURNAL_HEADER_SIZE + payload_len + IRR_JOURNAL_CRC_SIZE;
    if (total > out_cap) {
        return 0u;
    }
    put_u16(out, IRR_JOURNAL_MAGIC);
    put_u64(out + 2, seq);
    out[10] = kind;
    out[11] = payload_len;
    if (payload_len != 0u) {
        memcpy(out + IRR_JOURNAL_HEADER_SIZE, payload, payload_len);
    }
    uint32_t crc = irr_crc24(out, IRR_JOURNAL_HEADER_SIZE + payload_len);
    out[IRR_JOURNAL_HEADER_SIZE + payload_len] = (uint8_t)((crc >> 16) & 0xFFu);
    out[IRR_JOURNAL_HEADER_SIZE + payload_len + 1] = (uint8_t)((crc >> 8) & 0xFFu);
    out[IRR_JOURNAL_HEADER_SIZE + payload_len + 2] = (uint8_t)(crc & 0xFFu);
    return total;
}

/** @brief Decode and CRC-check one framed record. */
uint32_t irr_journal_decode(const uint8_t *in, uint32_t in_cap, uint64_t *seq,
                            uint8_t *kind, uint8_t *payload,
                            uint8_t *payload_len)
{
    if (in == NULL || in_cap < IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE) {
        return 0u;
    }
    if (get_u16(in) != IRR_JOURNAL_MAGIC) {
        return 0u;
    }
    uint8_t plen = in[11];
    uint64_t decoded_seq = get_u64(in + 2);
    if (plen > IRR_JOURNAL_MAX_PAYLOAD || in[10] > IRR_JOURNAL_KIND_MAX ||
        decoded_seq == 0u || decoded_seq == UINT64_MAX) {
        return 0u;
    }
    uint32_t total = IRR_JOURNAL_HEADER_SIZE + plen + IRR_JOURNAL_CRC_SIZE;
    if (total > in_cap) {
        return 0u;
    }
    uint32_t expected = ((uint32_t)in[IRR_JOURNAL_HEADER_SIZE + plen] << 16) |
                        ((uint32_t)in[IRR_JOURNAL_HEADER_SIZE + plen + 1] << 8) |
                        (uint32_t)in[IRR_JOURNAL_HEADER_SIZE + plen + 2];
    if (irr_crc24(in, IRR_JOURNAL_HEADER_SIZE + plen) != expected) {
        return 0u;
    }
    if (seq != NULL) {
        *seq = decoded_seq;
    }
    if (kind != NULL) {
        *kind = in[10];
    }
    if (payload_len != NULL) {
        *payload_len = plen;
    }
    if (payload != NULL && plen != 0u) {
        memcpy(payload, in + IRR_JOURNAL_HEADER_SIZE, plen);
    }
    return total;
}

/** @brief Bind a journal to a media region (recovery still required). */
void irr_journal_init(irr_journal_t *j, irr_media_t *media, uint32_t base_off,
                      uint32_t region_size)
{
    if (j == NULL) {
        return;
    }
    j->media = media;
    j->base_off = base_off;
    j->region_size = region_size;
    j->head = 0u;
    j->next_seq = 1u;
    j->count = 0u;
    j->torn = 0u;
    j->ready = false;
    j->status = IRR_JOURNAL_ERR_NOT_RECOVERED;
}

/**
 * @brief Test whether the configured region is inside byte-erasable media.
 * @param j  Journal instance.
 * @return   true when the region is valid.
 */
static bool valid_region(const irr_journal_t *j)
{
    return j != NULL && j->media != NULL && j->media->erase_size == 1u &&
           j->region_size >= IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE &&
           j->region_size <= j->media->size &&
           j->base_off <= j->media->size - j->region_size;
}

/** @brief Sync pending writes, then scan and retain a valid ordered prefix. */
uint32_t irr_journal_recover(irr_journal_t *j)
{
    if (j == NULL) {
        return 0u;
    }
    j->ready = false;
    j->head = 0u;
    j->count = 0u;
    j->torn = 0u;
    j->next_seq = 1u;
    if (!valid_region(j)) {
        j->status = IRR_JOURNAL_ERR_ARGUMENT;
        return 0u;
    }
    /* A previously failed sync may have left a complete unacknowledged record.
     * Resolve pending writes before scanning, then retain every valid sequence. */
    if (irr_media_sync(j->media) != IRR_MEDIA_OK) {
        j->status = IRR_JOURNAL_ERR_MEDIA;
        return 0u;
    }
    uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
    uint32_t off = 0u;
    bool tail = false;

    while (off < j->region_size) {
        uint32_t remaining = j->region_size - off;
        uint32_t want = remaining < (uint32_t)sizeof(buf) ? remaining
                                                          : (uint32_t)sizeof(buf);
        if (irr_media_read(j->media, j->base_off + off, buf, want) != IRR_MEDIA_OK) {
            j->status = IRR_JOURNAL_ERR_MEDIA;
            return j->count;
        }
        if (slot_is_erased(buf, want)) {
            tail = true;
            off += want;
            continue; /* also verify the rest of the tail is erased */
        }
        uint64_t seq = 0;
        uint8_t kind = 0;
        uint8_t plen = 0;
        uint32_t rec = irr_journal_decode(buf, want, &seq, &kind, NULL, &plen);
        if (tail || rec == 0u || seq != j->next_seq) {
            j->torn++;
            j->status = IRR_JOURNAL_ERR_CORRUPT;
            return j->count;
        }
        j->count++;
        j->next_seq = seq + 1u;
        off += rec;
        j->head = off;
    }

    j->ready = true;
    j->status = IRR_JOURNAL_OK;
    return j->count;
}

/** @brief Append a record with write, sync and read-back verification. */
uint64_t irr_journal_append(irr_journal_t *j, uint8_t kind,
                            const uint8_t *payload, uint8_t payload_len)
{
    if (j == NULL) {
        return 0u;
    }
    if (!j->ready) {
        return 0u;
    }
    if (!valid_region(j)) {
        j->ready = false;
        j->status = IRR_JOURNAL_ERR_ARGUMENT;
        return 0u;
    }
    if (j->next_seq == 0u || j->next_seq == UINT64_MAX) {
        j->status = IRR_JOURNAL_ERR_SEQUENCE;
        return 0u;
    }
    uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
    uint32_t total = irr_journal_encode(buf, sizeof(buf), j->next_seq, kind,
                                        payload, payload_len);
    if (total == 0u) {
        j->status = IRR_JOURNAL_ERR_ARGUMENT;
        return 0u;
    }
    if (total > j->region_size || j->head > j->region_size - total) {
        j->status = IRR_JOURNAL_ERR_FULL;
        return 0u;
    }
    if (irr_media_erase(j->media, j->base_off + j->head, total) != IRR_MEDIA_OK) {
        j->ready = false;
        j->status = IRR_JOURNAL_ERR_MEDIA;
        return 0u;
    }
    if (irr_media_write(j->media, j->base_off + j->head, buf, total) !=
        IRR_MEDIA_OK) {
        j->ready = false;
        j->status = IRR_JOURNAL_ERR_MEDIA;
        return 0u;
    }
    if (irr_media_sync(j->media) != IRR_MEDIA_OK) {
        j->ready = false;
        j->status = IRR_JOURNAL_ERR_MEDIA;
        return 0u;
    }
    uint8_t readback[sizeof(buf)];
    if (irr_media_read(j->media, j->base_off + j->head, readback, total) != IRR_MEDIA_OK ||
        memcmp(buf, readback, total) != 0) {
        j->ready = false;
        j->status = IRR_JOURNAL_ERR_MEDIA;
        return 0u;
    }
    uint64_t seq = j->next_seq;
    j->next_seq++;
    j->head += total;
    j->count++;
    j->status = IRR_JOURNAL_OK;
    return seq;
}

/** @brief Target self-check: append two records and recover them. */
int irr_journal_selfcheck(void)
{
    static uint8_t backing[512];
    irr_media_t media;
    irr_journal_t j;

    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_journal_init(&j, &media, 0, sizeof(backing));
    (void)irr_journal_recover(&j);

    uint8_t p1[4] = {1u, 2u, 3u, 4u};
    uint64_t id1 = irr_journal_append(&j, IRR_JOURNAL_KIND_OP_START, p1, 4u);
    if (id1 != 1u) {
        return 1;
    }
    uint64_t id2 = irr_journal_append(&j, IRR_JOURNAL_KIND_OP_COMMIT, p1, 4u);
    if (id2 != 2u) {
        return 1;
    }

    /* Recover from the medium and verify the next ID resumes after id2. */
    irr_journal_t j2;
    irr_journal_init(&j2, &media, 0, sizeof(backing));
    if (irr_journal_recover(&j2) != 2u) {
        return 1;
    }
    if (j2.next_seq != 3u) {
        return 1;
    }
    return 0;
}
