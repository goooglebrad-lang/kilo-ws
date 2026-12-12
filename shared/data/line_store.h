#ifndef IRR_SHARED_DATA_LINE_STORE_H
#define IRR_SHARED_DATA_LINE_STORE_H

/**
 * @file line_store.h
 * @brief Journal-backed per-PC line enable persistence (WUI-08 inherited OFF).
 *
 * @req WC-F-003
 *
 * CHECKPOINT payloads are little endian, never raw C structs. Version 1 is
 * 8 bytes: schema, three reserved zeros, four slot-only masks. Version 2 is
 * 24 bytes: schema, three reserved zeros, four entries of serial u32 + mask u8.
 * Serial zero means unused and requires mask zero; nonzero serials are unique.
 * Journal framing adds 15 bytes including CRC-24.
 *
 * Borrowed media and geometry require exclusive, stable ownership. Do not
 * reinitialize the media while attached. No product layout, authenticity,
 * rollback protection, formatting, provisioning, rollover or compaction is
 * provided. Lines without a validated checkpoint default to disabled.
 * Legacy slot-only records never authorize or acquire inferred identities.
 * Empty/legacy stores require explicit reconciliation, which persists trusted
 * serials with ALL lines OFF; a separate explicit enable is required afterward.
 * The owner must supply commissioned, validated serials, not discovery indices,
 * and authenticate reconciliation/enable requests. Serial identity here is not
 * hardware authentication. Old slot APIs always fail closed.
 *
 * The owner must serialize calls and treat failed OFF persistence as a safety
 * failure, not a durable disable. Any failed append fences all authorization
 * until successful recovery. A failed sync/readback can leave a complete record;
 * recovery may adopt it after successful sync and validation. This format cannot
 * distinguish an acknowledged write from such an unacknowledged complete write.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/journal.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum PCs represented by one line-enable checkpoint. */
#define IRR_LINE_STORE_MAX_PCS 4u
/** @brief Maximum lines (outlets) per PC. */
#define IRR_LINE_STORE_MAX_LINES 4u
/** @brief Line-enable checkpoint payload size in bytes. */
#define IRR_LINE_STORE_LEGACY_PAYLOAD_SIZE (4u + IRR_LINE_STORE_MAX_PCS)
#define IRR_LINE_STORE_PAYLOAD_SIZE (4u + 5u * IRR_LINE_STORE_MAX_PCS)
/** @brief Framed line-enable checkpoint record size in bytes. */
#define IRR_LINE_STORE_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + IRR_LINE_STORE_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)

/** @brief Line-enable store state. */
typedef struct {
    irr_journal_t journal;                          /**< Backing journal. */
    uint8_t mask[IRR_LINE_STORE_MAX_PCS];           /**< Per-PC line masks. */
    uint32_t serial[IRR_LINE_STORE_MAX_PCS];        /**< Stable identities, zero unused. */
    bool has_checkpoint;                            /**< Checkpoint exists; legacy is not authority. */
    bool ready;                                     /**< Recovery completed. */
    bool reconciliation_required;                  /**< No serial-bound checkpoint exists. */
} irr_line_store_t;

/** @brief Bind a line-enable store to a journal region. */
void irr_line_store_init(irr_line_store_t *store, irr_media_t *media,
                         uint32_t base_off, uint32_t region_size);

/** @brief Validate full region; empty/legacy succeeds but requires reconciliation, all OFF. */
bool irr_line_store_recover(irr_line_store_t *store);

/** @brief Persist current serial-bound state; refuses empty/legacy unreconciled state. */
bool irr_line_store_save(irr_line_store_t *store);

/** @brief Explicit trusted enrollment/replacement; resets ALL lines OFF durably.
 * @param serials Four serials, zero for unused entries; no duplicate nonzero values.
 * Does not import legacy masks or retain enables, even for unchanged identities.
 * Failure fences authorization if persistence was attempted. Never formats media.
 */
bool irr_line_store_reconcile(irr_line_store_t *store,
                              const uint32_t serials[IRR_LINE_STORE_MAX_PCS]);

/** @brief Query a commissioned serial's 0-based line; unknown/zero serial is OFF. */
bool irr_line_store_enabled_serial(const irr_line_store_t *store, uint32_t serial, uint8_t line);
/** @brief Persist OFF for an enrolled serial; failure is not durable OFF. */
bool irr_line_store_disable_serial(irr_line_store_t *store, uint32_t serial, uint8_t line);
/** @brief Persist ON for an enrolled serial before publishing; never auto-enrolls. */
bool irr_line_store_enable_serial(irr_line_store_t *store, uint32_t serial, uint8_t line);

/** @brief Legacy slot query: always false. Use the serial-keyed API. */
bool irr_line_store_enabled(const irr_line_store_t *store, uint32_t pc, uint8_t line);

/** @brief Legacy slot mutation: always false, never writes. */
bool irr_line_store_disable(irr_line_store_t *store, uint32_t pc, uint8_t line);

/** @brief Legacy slot mutation: always false, never writes. */
bool irr_line_store_enable(irr_line_store_t *store, uint32_t pc, uint8_t line);

#ifdef __cplusplus
}
#endif
#endif
