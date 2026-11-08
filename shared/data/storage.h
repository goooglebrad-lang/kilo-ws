#ifndef IRR_SHARED_DATA_STORAGE_H
#define IRR_SHARED_DATA_STORAGE_H

/**
 * @file storage.h
 * @brief Fixed-record storage probe (S05).
 *
 * @req FLS-T-002
 *
 * A bounded, in-memory fixed-record store with CRC-24 integrity, used to prove
 * round-trip of codec-serialized versioned configuration and fault-journal
 * records before the real FRAM/flash medium driver lands (S07). Each record is
 * fixed-size; a separate 32-bit min-serialization path (a plain key+value word,
 * non-codec) is kept as the bootloader/small-MCU fallback.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum stored records. */
#define IRR_STORAGE_MAX_RECORDS 16
/** @brief Maximum data bytes per record. */
#define IRR_STORAGE_RECORD_DATA 24

/** @brief One fixed storage record. */
typedef struct {
    uint32_t key;                    /**< Record key. */
    uint8_t data[IRR_STORAGE_RECORD_DATA]; /**< Record payload. */
    uint8_t length;                  /**< Payload length. */
    uint32_t crc;                    /**< CRC-24 in the low 24 bits. */
    bool valid;                      /**< Record is populated and intact. */
} irr_storage_record_t;

/** @brief Fixed-record storage. */
typedef struct {
    irr_storage_record_t records[IRR_STORAGE_MAX_RECORDS]; /**< Records. */
} irr_storage_t;

/**
 * @brief Initialise an empty store.
 * @param s  Store.
 */
void irr_storage_init(irr_storage_t *s);

/**
 * @brief Store a full (codec) record.
 * @param s       Store.
 * @param key     Record key.
 * @param data    Payload bytes.
 * @param length  Payload length.
 * @return        false when full or the length is too large.
 */
bool irr_storage_put(irr_storage_t *s, uint32_t key, const uint8_t *data, uint8_t length);

/**
 * @brief Load a full (codec) record.
 * @param s       Store.
 * @param key     Record key.
 * @param data    Receives the payload.
 * @param length  Receives the payload length.
 * @return        false when absent or corrupt.
 */
bool irr_storage_get(irr_storage_t *s, uint32_t key, uint8_t *data, uint8_t *length);

/**
 * @brief Store a 32-bit value on the min-serialization path.
 * @param s      Store.
 * @param key    Record key.
 * @param value  Value.
 * @return       false when full.
 */
bool irr_storage_put_u32(irr_storage_t *s, uint32_t key, uint32_t value);

/**
 * @brief Load a 32-bit value from the min-serialization path.
 * @param s      Store.
 * @param key    Record key.
 * @param value  Receives the value.
 * @return       false when absent or corrupt.
 */
bool irr_storage_get_u32(irr_storage_t *s, uint32_t key, uint32_t *value);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_STORAGE_H */
