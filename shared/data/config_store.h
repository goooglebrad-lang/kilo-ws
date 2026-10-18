#ifndef IRR_SHARED_DATA_CONFIG_STORE_H
#define IRR_SHARED_DATA_CONFIG_STORE_H

/*
 * Two-slot configuration commit and recovery (S07).
 *
 * Each slot holds one encoded record (see shared/data/record.h) whose payload
 * is [commit counter u32][user config]. Commit writes the new record (with an
 * incremented counter) to the inactive slot; a torn write fails the record CRC
 * and leaves the other slot valid. Recovery selects the valid slot with the
 * highest counter. The CRC is the atomic commit point.
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/data/media.h"
#include "shared/data/record.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_CONFIG_MAX_SIZE (IRR_RECORD_MAX_PAYLOAD - 4u)
#define IRR_CONFIG_SLOT_SIZE 64u

typedef struct {
    irr_media_t *media;
    uint32_t slot_a_off;
    uint32_t slot_b_off;
    uint32_t last_commit;
    int active_slot; /* -1 none, 0 A, 1 B */
} irr_config_store_t;

void irr_config_store_init(irr_config_store_t *cs, irr_media_t *media,
                           uint32_t slot_a_off, uint32_t slot_b_off);

/* Returns 0 and sets active_slot/last_commit on success; -1 if no valid slot. */
int irr_config_store_recover(irr_config_store_t *cs);

/* Commit a new config. Returns 0 on success, negative on media error. */
int irr_config_store_commit(irr_config_store_t *cs, uint16_t version,
                            const uint8_t *data, uint16_t len);

/* Load the active config. Returns 0 on success. */
int irr_config_store_load(irr_config_store_t *cs, uint16_t *version,
                          uint8_t *data, size_t data_size, uint16_t *len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_CONFIG_STORE_H */
