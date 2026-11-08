/**
 * @file revision.c
 * @brief Implementation of revision staging and reconcile (see revision.h).
 *
 * @req FLS-T-002
 */

#include "shared/data/revision.h"

#include <string.h>

/** @brief Configuration blob version used by the revision wrapper. */
#define IRR_REVISION_CONFIG_VERSION 1u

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

/** @brief Pack a revision blob, rejecting oversized input. */
uint16_t irr_revision_blob_pack(uint8_t *out, uint32_t revision, uint8_t armed,
                                const uint8_t *data, uint8_t len)
{
    if (out == NULL || len > IRR_REVISION_DATA_MAX || armed > 1u ||
        (len != 0u && data == NULL)) {
        return 0u; /* reject oversized payload instead of overflowing (F21) */
    }
    put_u32(out, revision);
    out[4] = armed;
    if (len != 0u) {
        memcpy(&out[5], data, len);
    }
    return (uint16_t)(5u + len);
}

/** @brief Unpack and validate a revision blob. */
bool irr_revision_blob_unpack(const uint8_t *in, uint16_t in_len,
                              uint32_t *revision, uint8_t *armed, uint8_t *data,
                              uint8_t *len)
{
    if (in == NULL || in_len < 5u || in_len > IRR_CONFIG_MAX_SIZE) {
        return false;
    }
    if (in[4] > 1u) {
        return false;
    }
    uint8_t dlen = (uint8_t)(in_len - 5u);
    if (revision != NULL) {
        *revision = get_u32(in);
    }
    if (armed != NULL) {
        *armed = in[4];
    }
    if (len != NULL) {
        *len = dlen;
    }
    if (data != NULL && dlen != 0u) {
        memcpy(data, &in[5], dlen);
    }
    return true;
}

/** @brief Recover the store and load the active configuration. */
void irr_revision_init(irr_revision_t *r, irr_config_store_t *store)
{
    memset(r, 0, sizeof(*r));
    r->store = store;

    uint16_t version = 0;
    uint8_t blob[IRR_CONFIG_MAX_SIZE];
    uint16_t blen = 0;
    if (irr_config_store_load(store, &version, blob, sizeof(blob), &blen) != 0) {
        return; /* no valid config: unarmed */
    }
    if (version != IRR_REVISION_CONFIG_VERSION) {
        return; /* unsupported schema cannot establish an armed state */
    }
    irr_revision_blob_unpack(blob, blen, &r->revision, &r->armed, r->data, &r->len);
}

/** @brief Stage a revision without changing state on invalid input. */
bool irr_revision_stage(irr_revision_t *r, uint32_t revision, uint8_t armed,
                        const uint8_t *data, uint8_t len)
{
    if (r == NULL || len > IRR_REVISION_DATA_MAX || armed > 1u ||
        (len != 0u && data == NULL)) {
        return false;
    }
    r->has_staged = true;
    r->staged_revision = revision;
    r->staged_armed = armed;
    r->staged_len = len;
    if (len != 0u) {
        memcpy(r->staged_data, data, len);
    }
    return true;
}

/** @brief Commit the staged revision, reconcile it, and unarm on failure. */
int irr_revision_commit(irr_revision_t *r)
{
    if (!r->has_staged) {
        return -1;
    }

    uint8_t blob[IRR_CONFIG_MAX_SIZE];
    uint16_t blen = irr_revision_blob_pack(blob, r->staged_revision,
                                            r->staged_armed, r->staged_data,
                                            r->staged_len);
    if (blen == 0u) {
        return -1;
    }
    if (irr_config_store_commit(r->store, IRR_REVISION_CONFIG_VERSION, blob,
                                blen) != 0) {
        irr_revision_unarm(r);
        return -1;
    }

    if (!irr_revision_reconcile(r)) {
        irr_revision_unarm(r);
        return -1;
    }

    r->revision = r->staged_revision;
    r->armed = r->staged_armed;
    r->len = r->staged_len;
    memcpy(r->data, r->staged_data, r->staged_len);
    r->has_staged = false;
    return 0;
}

/** @brief Verify the committed configuration matches the staged revision. */
bool irr_revision_reconcile(irr_revision_t *r)
{
    if (!r->has_staged) {
        return false;
    }
    uint16_t version = 0;
    uint8_t blob[IRR_CONFIG_MAX_SIZE];
    uint16_t blen = 0;
    if (irr_config_store_load(r->store, &version, blob, sizeof(blob), &blen) != 0) {
        return false;
    }
    if (version != IRR_REVISION_CONFIG_VERSION) {
        return false;
    }

    uint32_t revision = 0;
    uint8_t armed = 0;
    uint8_t data[IRR_REVISION_DATA_MAX];
    uint8_t len = 0;
    if (!irr_revision_blob_unpack(blob, blen, &revision, &armed, data, &len)) {
        return false;
    }
    if (revision != r->staged_revision || armed != r->staged_armed ||
        len != r->staged_len) {
        return false;
    }
    if (len != 0u && memcmp(data, r->staged_data, len) != 0) {
        return false;
    }
    return true;
}

/** @brief Persist the safe unarmed state (best effort). */
void irr_revision_unarm(irr_revision_t *r)
{
    r->armed = 0;

    /* Persist the safe (unarmed) state, best effort. */
    uint8_t blob[IRR_CONFIG_MAX_SIZE];
    uint16_t blen = irr_revision_blob_pack(blob, r->revision, 0, r->data, r->len);
    (void)irr_config_store_commit(r->store, IRR_REVISION_CONFIG_VERSION, blob, blen);
}
