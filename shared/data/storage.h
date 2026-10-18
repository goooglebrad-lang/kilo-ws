#ifndef IRR_SHARED_DATA_STORAGE_H
#define IRR_SHARED_DATA_STORAGE_H

/*
 * Fixed-record storage probe (S05).
 *
 * A bounded, in-memory fixed-record store with CRC24 integrity, used to prove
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

#define IRR_STORAGE_MAX_RECORDS 16
#define IRR_STORAGE_RECORD_DATA 24

typedef struct {
    uint32_t key;
    uint8_t data[IRR_STORAGE_RECORD_DATA];
    uint8_t length;
    uint32_t crc; /* CRC24 in the low 24 bits */
    bool valid;
} irr_storage_record_t;

typedef struct {
    irr_storage_record_t records[IRR_STORAGE_MAX_RECORDS];
} irr_storage_t;

void irr_storage_init(irr_storage_t *s);

/* Full (codec) record path. Returns false if full or length too large. */
bool irr_storage_put(irr_storage_t *s, uint32_t key, const uint8_t *data, uint8_t length);
bool irr_storage_get(irr_storage_t *s, uint32_t key, uint8_t *data, uint8_t *length);

/* 32-bit min-serialization path (non-codec fallback). */
bool irr_storage_put_u32(irr_storage_t *s, uint32_t key, uint32_t value);
bool irr_storage_get_u32(irr_storage_t *s, uint32_t key, uint32_t *value);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_STORAGE_H */
