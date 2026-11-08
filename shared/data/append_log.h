#ifndef IRR_SHARED_DATA_APPEND_LOG_H
#define IRR_SHARED_DATA_APPEND_LOG_H

/**
 * @file append_log.h
 * @brief Append/recovery primitive for operation claims, counters and audit
 *        events (S07).
 *
 * @req FLS-T-002
 *
 * A bounded linear log of fixed-size entries; high-level history and query
 * services build on this at S15.
 *
 * Entry layout (little-endian):
 * - [0..3] id (u32)
 * - [4] kind (u8)
 * - [5] data length (u8)
 * - [6..13] data[8]
 * - [14..16] CRC-24 over bytes [0..14]
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum entry payload bytes. */
#define IRR_LOG_ENTRY_DATA 8u
/** @brief Encoded entry size in bytes. */
#define IRR_LOG_ENTRY_SIZE 17u

/** @brief One decoded log entry. */
typedef struct {
    uint32_t id;                     /**< Entry identity. */
    uint8_t kind;                    /**< Entry kind. */
    uint8_t data[IRR_LOG_ENTRY_DATA];/**< Entry payload. */
    uint8_t len;                     /**< Payload length. */
} irr_log_entry_t;

/** @brief Bounded linear append log state. */
typedef struct {
    irr_media_t *media; /**< Backing media. */
    uint32_t base_off;  /**< Log region start. */
    uint32_t slot_count;/**< Log capacity in slots. */
    uint32_t head;      /**< Next free slot. */
    uint32_t next_id;   /**< Next entry ID. */
    uint32_t count;     /**< Valid entries recovered. */
} irr_append_log_t;

/**
 * @brief Bind an append log to a media region.
 * @param log         Log.
 * @param media       Backing media.
 * @param base_off    Region start offset.
 * @param slot_count  Region capacity in slots.
 */
void irr_append_log_init(irr_append_log_t *log, irr_media_t *media,
                         uint32_t base_off, uint32_t slot_count);

/**
 * @brief Scan the log, retaining the leading contiguous valid run.
 *
 * A torn tail is discarded. Returns the number of valid entries.
 *
 * @param log  Log.
 * @return     Valid entry count.
 */
uint32_t irr_append_log_recover(irr_append_log_t *log);

/**
 * @brief Append an entry.
 * @param log   Log.
 * @param kind  Entry kind.
 * @param data  Payload bytes.
 * @param len   Payload length.
 * @return      0 on success, negative when full or on media error.
 */
int irr_append_log_append(irr_append_log_t *log, uint8_t kind, const uint8_t *data,
                          uint8_t len);

/**
 * @brief Read the index-th entry (0-based).
 * @param log    Log.
 * @param index  Entry index.
 * @param out    Receives the entry.
 * @return       0 on success.
 */
int irr_append_log_read(const irr_append_log_t *log, uint32_t index,
                        irr_log_entry_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_APPEND_LOG_H */
