/**
 * @file append_log.c
 * @brief Implementation of the bounded append log (see append_log.h).
 *
 * @req FLS-T-002
 */

#include "shared/data/append_log.h"

#include <string.h>

#include "shared/comm/crc24.h"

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
 * @brief Media offset of a log slot.
 * @param log   Log.
 * @param slot  Slot index.
 * @return      Byte offset.
 */
static uint32_t entry_off(const irr_append_log_t *log, uint32_t slot)
{
    return log->base_off + slot * IRR_LOG_ENTRY_SIZE;
}

/** @brief Bind an append log to a media region. */
void irr_append_log_init(irr_append_log_t *log, irr_media_t *media,
                         uint32_t base_off, uint32_t slot_count)
{
    log->media = media;
    log->base_off = base_off;
    log->slot_count = slot_count;
    log->head = 0;
    log->next_id = 1;
    log->count = 0;
}

/**
 * @brief Decode and CRC-check one log entry.
 * @param buf  Encoded entry.
 * @param out  Receives the entry.
 * @return     0 on success, -1 when invalid.
 */
static int decode_entry(const uint8_t *buf, irr_log_entry_t *out)
{
    uint32_t expected = ((uint32_t)buf[14] << 16) |
                        ((uint32_t)buf[15] << 8) |
                        ((uint32_t)buf[16]);
    if (irr_crc24(buf, 14u) != expected) {
        return -1;
    }
    uint8_t len = buf[5];
    if (len > IRR_LOG_ENTRY_DATA) {
        return -1;
    }
    out->id = get_u32(buf);
    out->kind = buf[4];
    out->len = len;
    memcpy(out->data, &buf[6], len);
    return 0;
}

/** @brief Scan the log, retaining the leading contiguous valid run. */
uint32_t irr_append_log_recover(irr_append_log_t *log)
{
    uint8_t buf[IRR_LOG_ENTRY_SIZE];
    uint32_t count = 0;

    for (uint32_t i = 0; i < log->slot_count; i++) {
        if (irr_media_read(log->media, entry_off(log, i), buf, IRR_LOG_ENTRY_SIZE) !=
            IRR_MEDIA_OK) {
            break;
        }
        irr_log_entry_t e;
        if (decode_entry(buf, &e) != 0 || e.id != count + 1u) {
            break; /* torn tail or out-of-order: stop here */
        }
        count++;
    }

    log->count = count;
    log->head = count;
    log->next_id = count + 1u;
    return count;
}

/** @brief Append an entry with erase, write and CRC framing. */
int irr_append_log_append(irr_append_log_t *log, uint8_t kind, const uint8_t *data,
                          uint8_t len)
{
    if (log->head >= log->slot_count) {
        return -1; /* full */
    }
    if (len > IRR_LOG_ENTRY_DATA) {
        return -1;
    }

    uint8_t buf[IRR_LOG_ENTRY_SIZE];
    put_u32(buf, log->next_id);
    buf[4] = kind;
    buf[5] = len;
    memset(&buf[6], 0, IRR_LOG_ENTRY_DATA);
    if (len != 0u) {
        memcpy(&buf[6], data, len);
    }
    uint32_t crc = irr_crc24(buf, 14u);
    buf[14] = (uint8_t)((crc >> 16) & 0xFF);
    buf[15] = (uint8_t)((crc >> 8) & 0xFF);
    buf[16] = (uint8_t)(crc & 0xFF);

    uint32_t off = entry_off(log, log->head);
    if (irr_media_erase(log->media, off, IRR_LOG_ENTRY_SIZE) != IRR_MEDIA_OK) {
        return -1;
    }
    if (irr_media_write(log->media, off, buf, IRR_LOG_ENTRY_SIZE) != IRR_MEDIA_OK) {
        return -1;
    }

    log->head++;
    log->next_id++;
    log->count++;
    return 0;
}

/** @brief Read and validate the index-th entry (0-based). */
int irr_append_log_read(const irr_append_log_t *log, uint32_t index,
                        irr_log_entry_t *out)
{
    if (index >= log->count) {
        return -1;
    }
    uint8_t buf[IRR_LOG_ENTRY_SIZE];
    if (irr_media_read(log->media, entry_off(log, index), buf, IRR_LOG_ENTRY_SIZE) !=
        IRR_MEDIA_OK) {
        return -1;
    }
    return decode_entry(buf, out);
}
