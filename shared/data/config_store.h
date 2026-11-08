#ifndef IRR_SHARED_DATA_CONFIG_STORE_H
#define IRR_SHARED_DATA_CONFIG_STORE_H

/**
 * @file config_store.h
 * @brief Two-slot configuration commit and recovery (S07).
 *
 * @req FLS-T-002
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

/** @brief Maximum user configuration payload (record limit minus counter). */
#define IRR_CONFIG_MAX_SIZE (IRR_RECORD_MAX_PAYLOAD - 4u)
/** @brief Size of each configuration slot in bytes. */
#define IRR_CONFIG_SLOT_SIZE 64u

/** @brief Two-slot configuration store state. */
typedef struct {
    irr_media_t *media; /**< Backing media. */
    uint32_t slot_a_off;/**< Slot A offset. */
    uint32_t slot_b_off;/**< Slot B offset. */
    uint32_t last_commit; /**< Commit counter of the active slot. */
    int active_slot;    /**< -1 none, 0 A, 1 B. */
} irr_config_store_t;

/**
 * @brief Bind a configuration store to two media slots.
 * @param cs          Store.
 * @param media       Backing media.
 * @param slot_a_off  Slot A offset.
 * @param slot_b_off  Slot B offset.
 */
void irr_config_store_init(irr_config_store_t *cs, irr_media_t *media,
                           uint32_t slot_a_off, uint32_t slot_b_off);

/**
 * @brief Recover the newest valid configuration slot.
 * @param cs  Store.
 * @return    0 with active_slot/last_commit set, or -1 when no slot is valid.
 */
int irr_config_store_recover(irr_config_store_t *cs);

/**
 * @brief Commit a new configuration to the inactive slot.
 * @param cs       Store.
 * @param version  Configuration version.
 * @param data     User configuration bytes.
 * @param len      User configuration length.
 * @return         0 on success, negative on media error.
 */
int irr_config_store_commit(irr_config_store_t *cs, uint16_t version,
                            const uint8_t *data, uint16_t len);

/**
 * @brief Load the active configuration.
 * @param cs         Store.
 * @param version    Receives the configuration version.
 * @param data       Receives the user configuration.
 * @param data_size  Destination capacity.
 * @param len        Receives the user configuration length.
 * @return           0 on success.
 */
int irr_config_store_load(irr_config_store_t *cs, uint16_t *version,
                          uint8_t *data, size_t data_size, uint16_t *len);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_CONFIG_STORE_H */
