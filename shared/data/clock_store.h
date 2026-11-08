#ifndef IRR_SHARED_DATA_CLOCK_STORE_H
#define IRR_SHARED_DATA_CLOCK_STORE_H

/**
 * @file clock_store.h
 * @brief Journal-backed clock-authority checkpoint persistence.
 *
 * @req FLS-T-010
 *
 * Version-1 CHECKPOINT payload (little endian; never a raw C struct): 0 schema;
 * 1 source; 2 UTC-valid; 3 limits-configured; 4 UTC year u16; 6..10
 * month/day/hour/minute/second; 11 millis u16; 13 UTC offset i16; 15 fixed
 * offset i16; 17 sync monotonic i64; 25 base error u64; 33 drift ppm u64; 41
 * boot ID u32; 45 reset reason; 46 restart count u32; 50 max holdover i64; 58
 * max error u64; 66 change generation u64; 74..75 reserved zero. Journal
 * framing adds 15 bytes, including CRC-24.
 *
 * Borrowed media, geometry and its separate byte-erasable region require
 * exclusive, stable ownership. Do not reinitialize the media while attached. No
 * product layout, authenticity, rollback protection, formatting, provisioning,
 * rollover or compaction is provided. A readable full journal cannot append.
 */

#include "shared/control/clock_authority.h"
#include "shared/control/journal.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Clock checkpoint payload size in bytes. */
#define IRR_CLOCK_STORE_PAYLOAD_SIZE 76u
/** @brief Framed clock checkpoint record size in bytes. */
#define IRR_CLOCK_STORE_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + IRR_CLOCK_STORE_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)

/** @brief Clock checkpoint store state. */
typedef struct {
    irr_journal_t journal; /**< Backing journal. */
    uint64_t generation;   /**< Last persisted generation. */
    bool has_checkpoint;   /**< A checkpoint was recovered. */
    bool ready;            /**< Recovery completed successfully. */
} irr_clock_store_t;

/**
 * @brief Bind a clock store to a journal region.
 * @param store        Store.
 * @param media        Backing media.
 * @param base_off     Region start offset.
 * @param region_size  Region size in bytes.
 */
void irr_clock_store_init(irr_clock_store_t *store, irr_media_t *media,
                          uint32_t base_off, uint32_t region_size);

/**
 * @brief Recover the newest clock checkpoint.
 *
 * On failure neither output is changed. Empty media succeeds with
 * @p has_checkpoint false and leaves @p out unchanged. Recovered UTC is
 * historical and invalid.
 *
 * @param s               Store.
 * @param out             Receives the recovered authority.
 * @param has_checkpoint  Receives whether a checkpoint was found.
 * @return                true on successful recovery.
 */
bool irr_clock_store_recover(irr_clock_store_t *store, irr_clock_authority_t *out,
                             bool *has_checkpoint);

/**
 * @brief Append a clock checkpoint.
 *
 * Requires successful recovery; a failed append may require recovery again.
 *
 * @param s  Store.
 * @param c  Authority to persist.
 * @return           true when the checkpoint was durably appended.
 */
bool irr_clock_store_save(irr_clock_store_t *store,
                          const irr_clock_authority_t *authority);

#ifdef __cplusplus
}
#endif
#endif
