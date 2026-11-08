#ifndef IRR_SHARED_DATA_REVISION_H
#define IRR_SHARED_DATA_REVISION_H

/**
 * @file revision.h
 * @brief Revision staging, reconciliation and safe unarmed fallback (S07).
 *
 * @req FLS-T-002
 *
 * The configuration blob encodes [revision u32][armed u8][data...]. A change is
 * staged, committed to the two-slot store, then reconciled by reading it back;
 * any mismatch or media failure leaves the system in the unarmed (safe) state,
 * which is also persisted.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/config_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum user revision payload in bytes. */
#define IRR_REVISION_DATA_MAX (IRR_CONFIG_MAX_SIZE - 5u)

/** @brief Revision staging state. */
typedef struct {
    irr_config_store_t *store; /**< Backing two-slot store. */
    uint32_t revision;         /**< Active revision. */
    uint8_t armed;             /**< 0 unarmed (safe), 1 armed. */
    uint8_t data[IRR_REVISION_DATA_MAX]; /**< Active data. */
    uint8_t len;               /**< Active data length. */

    bool has_staged;           /**< A staged revision exists. */
    uint32_t staged_revision;  /**< Staged revision. */
    uint8_t staged_armed;      /**< Staged armed flag. */
    uint8_t staged_data[IRR_REVISION_DATA_MAX]; /**< Staged data. */
    uint8_t staged_len;        /**< Staged data length. */
} irr_revision_t;

/**
 * @brief Pack a revision blob.
 * @param out       Destination buffer.
 * @param revision  Revision number.
 * @param armed     Armed flag.
 * @param data      Data bytes.
 * @param len       Data length.
 * @return          Packed length.
 */
uint16_t irr_revision_blob_pack(uint8_t *out, uint32_t revision, uint8_t armed,
                                const uint8_t *data, uint8_t len);

/**
 * @brief Unpack and validate a revision blob.
 * @param in        Encoded blob.
 * @param in_len    Encoded length.
 * @param revision  Receives the revision.
 * @param armed     Receives the armed flag.
 * @param data      Receives the data.
 * @param len       Receives the data length.
 * @return          false on malformed input.
 */
bool irr_revision_blob_unpack(const uint8_t *in, uint16_t in_len,
                              uint32_t *revision, uint8_t *armed, uint8_t *data,
                              uint8_t *len);

/**
 * @brief Recover the store and load the active configuration.
 *
 * Leaves the system unarmed on failure.
 *
 * @param r      Revision state.
 * @param store  Backing store.
 */
void irr_revision_init(irr_revision_t *r, irr_config_store_t *store);

/**
 * @brief Stage a revision without changing active or staged state on invalid input.
 * @param r         Revision state.
 * @param revision  Revision number.
 * @param armed     Armed flag.
 * @param data      Data bytes.
 * @param len       Data length.
 * @return          false for invalid/oversized input.
 */
bool irr_revision_stage(irr_revision_t *r, uint32_t revision, uint8_t armed,
                        const uint8_t *data, uint8_t len);

/**
 * @brief Commit the staged revision and reconcile it.
 * @param r  Revision state.
 * @return   0 on success; the system is unarmed on failure.
 */
int irr_revision_commit(irr_revision_t *r);

/**
 * @brief Test whether the committed configuration matches the staged revision.
 * @param r  Revision state.
 * @return   true when reconciled.
 */
bool irr_revision_reconcile(irr_revision_t *r);

/**
 * @brief Safe unarmed fallback: clear the armed flag and persist it.
 * @param r  Revision state.
 */
void irr_revision_unarm(irr_revision_t *r);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_REVISION_H */
