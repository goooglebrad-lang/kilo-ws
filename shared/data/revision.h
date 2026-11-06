#ifndef IRR_SHARED_DATA_REVISION_H
#define IRR_SHARED_DATA_REVISION_H

/*
 * Revision staging, reconciliation and safe unarmed fallback (S07).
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

#define IRR_REVISION_DATA_MAX (IRR_CONFIG_MAX_SIZE - 5u)

typedef struct {
    irr_config_store_t *store;
    uint32_t revision;
    uint8_t armed; /* 0 unarmed (safe), 1 armed */
    uint8_t data[IRR_REVISION_DATA_MAX];
    uint8_t len;

    bool has_staged;
    uint32_t staged_revision;
    uint8_t staged_armed;
    uint8_t staged_data[IRR_REVISION_DATA_MAX];
    uint8_t staged_len;
} irr_revision_t;

uint16_t irr_revision_blob_pack(uint8_t *out, uint32_t revision, uint8_t armed,
                                const uint8_t *data, uint8_t len);

bool irr_revision_blob_unpack(const uint8_t *in, uint16_t in_len,
                              uint32_t *revision, uint8_t *armed, uint8_t *data,
                              uint8_t *len);

/* Recover the store and load the active configuration; unarmed on failure. */
void irr_revision_init(irr_revision_t *r, irr_config_store_t *store);

/* Reject invalid/oversized input without changing active or staged state. */
bool irr_revision_stage(irr_revision_t *r, uint32_t revision, uint8_t armed,
                        const uint8_t *data, uint8_t len);

/* Commit the staged revision, then reconcile; unarm on failure. */
int irr_revision_commit(irr_revision_t *r);

/* True when the committed config matches the staged revision. */
bool irr_revision_reconcile(irr_revision_t *r);

/* Safe unarmed fallback: clear the armed flag and persist it. */
void irr_revision_unarm(irr_revision_t *r);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_REVISION_H */
