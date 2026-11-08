/**
 * @file update.c
 * @brief Implementation of the host update/recovery workflow (see update.h).
 *
 * @req SYS-T-012
 */

#include "shared/data/update.h"

#include <string.h>

#include "shared/comm/hash.h"

/**
 * @brief Durable state blob (21 bytes, little-endian).
 *
 * - [0..3] role (u32)
 * - [4..7] version (u32)
 * - [8..11] length (u32)
 * - [12..15] hash (u32)
 * - [16..19] received (u32)
 * - [20] state (u8): 0 idle, 1 staging, 2 active
 */

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/** @brief Initialise the update workflow. */
void irr_update_init(irr_update_t *u, irr_config_store_t *store, irr_media_t *media,
                     uint32_t stage_off, uint32_t stage_size, uint32_t role,
                     bool role_updatable)
{
    u->store = store;
    u->media = media;
    u->stage_off = stage_off;
    u->stage_size = stage_size;
    u->role = role;
    u->role_updatable = role_updatable;
    u->maintenance = false;

    memset(&u->manifest, 0, sizeof(u->manifest));
    u->received = 0u;
    u->running_hash = irr_crc32(NULL, 0u);
    u->state = IRR_UPDATE_ST_IDLE;
}

/** @brief Recompute the running hash over staged bytes [0, received). */
static void recompute_hash(irr_update_t *u)
{
    irr_hash_ctx_t c;
    irr_hash_init(&c);
    uint8_t buf[64];
    uint32_t remaining = u->received;
    uint32_t off = u->stage_off;
    while (remaining > 0u) {
        uint32_t n = remaining < (uint32_t)sizeof(buf) ? remaining : (uint32_t)sizeof(buf);
        if (irr_media_read(u->media, off, buf, n) != IRR_MEDIA_OK) {
            u->running_hash = 0u; /* unreadable staging: verify will fail */
            return;
        }
        irr_hash_update(&c, buf, (size_t)n);
        off += n;
        remaining -= n;
    }
    u->running_hash = irr_hash_final(&c);
}

/** @brief Load durable progress and resume the appropriate state. */
void irr_update_recover(irr_update_t *u)
{
    u->state = IRR_UPDATE_ST_IDLE;
    u->received = 0u;
    memset(&u->manifest, 0, sizeof(u->manifest));

    if (irr_config_store_recover(u->store) != 0) {
        return; /* no durable record -> idle */
    }
    uint8_t blob[IRR_UPDATE_STATE_BLOB_SIZE];
    uint16_t len = 0u;
    uint16_t version = 0u;
    if (irr_config_store_load(u->store, &version, blob, sizeof(blob), &len) != 0) {
        return;
    }
    if (version != IRR_UPDATE_VERSION || len < IRR_UPDATE_STATE_BLOB_SIZE) {
        return;
    }

    uint8_t st = blob[20];
    if (st == 0u || st == 2u) { /* idle (cleared) or active */
        u->state = (st == 2u) ? IRR_UPDATE_ST_ACTIVE : IRR_UPDATE_ST_IDLE;
        return;
    }
    if (st != 1u) {
        return; /* unknown durable state -> idle */
    }

    u->manifest.role = get_u32(&blob[0]);
    u->manifest.version = get_u32(&blob[4]);
    u->manifest.length = get_u32(&blob[8]);
    u->manifest.hash = get_u32(&blob[12]);
    u->received = get_u32(&blob[16]);

    if (u->manifest.role != u->role || u->manifest.length > u->stage_size) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return;
    }

    recompute_hash(u);
    if (u->received == u->manifest.length && u->running_hash == u->manifest.hash) {
        u->state = IRR_UPDATE_ST_VERIFIED; /* resume ready to activate */
    } else {
        u->state = IRR_UPDATE_ST_STAGING; /* resume receiving */
    }
}

/** @brief Declare maintenance ownership. */
void irr_update_set_maintenance(irr_update_t *u, bool held)
{
    u->maintenance = held;
}

/**
 * @brief Persist the durable progress record.
 * @param u   Update state.
 * @param st  Durable state byte.
 * @return    0 on success.
 */
static int persist_state(irr_update_t *u, uint8_t st)
{
    uint8_t blob[IRR_UPDATE_STATE_BLOB_SIZE];
    put_u32(&blob[0], u->manifest.role);
    put_u32(&blob[4], u->manifest.version);
    put_u32(&blob[8], u->manifest.length);
    put_u32(&blob[12], u->manifest.hash);
    put_u32(&blob[16], u->received);
    blob[20] = st;
    return irr_config_store_commit(u->store, IRR_UPDATE_VERSION, blob,
                                   IRR_UPDATE_STATE_BLOB_SIZE);
}

/** @brief Begin a transfer with a validated manifest. */
int irr_update_begin(irr_update_t *u, const irr_manifest_t *m)
{
    if (!u->role_updatable) {
        u->state = IRR_UPDATE_ST_UNAVAILABLE;
        return IRR_UPDATE_ERR_UNAVAILABLE;
    }
    if (!u->maintenance) {
        return IRR_UPDATE_ERR_MAINTENANCE;
    }
    if (u->state != IRR_UPDATE_ST_IDLE && u->state != IRR_UPDATE_ST_REJECTED) {
        return IRR_UPDATE_ERR_BUSY;
    }
    if (m->role != u->role) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_ROLE;
    }
    if (m->version == 0u) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_VERSION;
    }
    if (m->length == 0u || m->length > u->stage_size) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_LENGTH;
    }

    u->manifest = *m;
    u->received = 0u;
    u->running_hash = irr_crc32(NULL, 0u);
    u->state = IRR_UPDATE_ST_STAGING;

    if (persist_state(u, 1u) != 0) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_MEDIA;
    }
    return IRR_UPDATE_OK;
}

/** @brief Stage the next chunk and advance durable progress. */
int irr_update_chunk(irr_update_t *u, const uint8_t *data, uint32_t len)
{
    if (u->state != IRR_UPDATE_ST_STAGING) {
        return IRR_UPDATE_ERR_STATE;
    }
    if (len == 0u) {
        return IRR_UPDATE_OK;
    }
    if (len > u->manifest.length - u->received) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_LENGTH;
    }

    uint32_t off = u->stage_off + u->received;
    if (irr_media_erase(u->media, off, len) != IRR_MEDIA_OK) {
        return IRR_UPDATE_ERR_MEDIA;
    }
    if (irr_media_write(u->media, off, data, len) != IRR_MEDIA_OK) {
        return IRR_UPDATE_ERR_MEDIA;
    }

    irr_hash_ctx_t c;
    /* The running hash is stored finalized; the internal CRC state is its
     * bitwise complement, so resume by restoring it before appending. */
    c.state = ~u->running_hash;
    irr_hash_update(&c, data, (size_t)len);
    u->running_hash = irr_hash_final(&c);
    u->received += len;

    if (persist_state(u, 1u) != 0) {
        return IRR_UPDATE_ERR_MEDIA;
    }
    return IRR_UPDATE_OK;
}

/** @brief Verify received length and content hash. */
int irr_update_finalize(irr_update_t *u)
{
    if (u->state != IRR_UPDATE_ST_STAGING) {
        return IRR_UPDATE_ERR_STATE;
    }
    if (u->received != u->manifest.length) {
        return IRR_UPDATE_ERR_LENGTH;
    }
    if (u->running_hash != u->manifest.hash) {
        u->state = IRR_UPDATE_ST_REJECTED;
        return IRR_UPDATE_ERR_HASH;
    }
    u->state = IRR_UPDATE_ST_VERIFIED;
    return IRR_UPDATE_OK;
}

/** @brief Atomically commit activation from VERIFIED. */
int irr_update_activate(irr_update_t *u)
{
    if (u->state != IRR_UPDATE_ST_VERIFIED) {
        return IRR_UPDATE_ERR_STATE;
    }
    if (persist_state(u, 2u) != 0) {
        return IRR_UPDATE_ERR_MEDIA;
    }
    u->state = IRR_UPDATE_ST_ACTIVE;
    return IRR_UPDATE_OK;
}

/** @brief Discard the staged image and clear durable progress. */
void irr_update_reject(irr_update_t *u)
{
    u->state = IRR_UPDATE_ST_REJECTED;
    u->received = 0u;
    memset(&u->manifest, 0, sizeof(u->manifest));
    (void)persist_state(u, 0u); /* clear the durable record */
}

/** @brief Current update state. */
irr_update_state_t irr_update_state(const irr_update_t *u)
{
    return u->state;
}

/** @brief Durable bytes received. */
uint32_t irr_update_received(const irr_update_t *u)
{
    return u->received;
}

/** @brief Test whether an update is in progress. */
bool irr_update_in_progress(const irr_update_t *u)
{
    return u->state == IRR_UPDATE_ST_STAGING || u->state == IRR_UPDATE_ST_VERIFIED;
}

/** @brief Target self-check: full staged transfer, verification and activation. */
int irr_update_selfcheck(void)
{
    static uint8_t backing[2u * IRR_CONFIG_SLOT_SIZE + 64u];
    irr_media_t media;
    irr_config_store_t store;
    irr_update_t u;

    memset(backing, 0xFF, sizeof(backing));
    irr_media_init(&media, IRR_MEDIA_FRAM, backing, sizeof(backing), 1u);
    irr_config_store_init(&store, &media, 0, IRR_CONFIG_SLOT_SIZE);
    irr_update_init(&u, &store, &media, 2u * IRR_CONFIG_SLOT_SIZE, 64u,
                    IRR_UPDATE_ROLE_WC_CCU, true);
    irr_update_set_maintenance(&u, true);

    uint8_t image[4] = {1, 2, 3, 4};
    irr_manifest_t m = {IRR_UPDATE_ROLE_WC_CCU, 2u, 4u, irr_crc32(image, 4u)};
    if (irr_update_begin(&u, &m) != IRR_UPDATE_OK) {
        return 1;
    }
    if (irr_update_chunk(&u, image, 4u) != IRR_UPDATE_OK) {
        return 1;
    }
    if (irr_update_finalize(&u) != IRR_UPDATE_OK) {
        return 1;
    }
    return (irr_update_activate(&u) == IRR_UPDATE_OK) ? 0 : 1;
}
