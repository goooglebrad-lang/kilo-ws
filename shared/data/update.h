#ifndef IRR_SHARED_DATA_UPDATE_H
#define IRR_SHARED_DATA_UPDATE_H

/*
 * Host update and recovery workflow (S16), shared C11 over the S07 primitives.
 *
 * A chunked image transfer with durable progress and explicit activation states.
 * A manifest declares the target role, version, length and content hash; chunks
 * are staged to a fixed media region and progress is persisted to the two-slot
 * store so an interruption at any chunk/erase/activation boundary resumes
 * instead of running a partial image. A wrong role/version/length/hash is
 * rejected and the staged image is discarded. Per-role capability is explicit:
 * fixed-hardware roles report UNAVAILABLE rather than silently succeeding.
 *
 * This is a host recovery model, not production bootloader validation.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/data/config_store.h"
#include "shared/data/media.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_UPDATE_VERSION 1u
#define IRR_UPDATE_STATE_BLOB_SIZE 21u

typedef enum {
    IRR_UPDATE_ROLE_PC = 0,
    IRR_UPDATE_ROLE_VC = 1,
    IRR_UPDATE_ROLE_WC_CCU = 2,
    IRR_UPDATE_ROLE_WC_PSU = 3,
    IRR_UPDATE_ROLE_COUNT = 4
} irr_update_role_t;

typedef enum {
    IRR_UPDATE_ST_IDLE = 0,
    IRR_UPDATE_ST_STAGING = 1,
    IRR_UPDATE_ST_ACTIVE = 2,
    IRR_UPDATE_ST_VERIFIED = 3, /* in-memory: finalize passed, awaiting activate */
    IRR_UPDATE_ST_REJECTED = 4, /* in-memory: rejected, awaiting next begin */
    IRR_UPDATE_ST_UNAVAILABLE = 5
} irr_update_state_t;

typedef enum {
    IRR_UPDATE_OK = 0,
    IRR_UPDATE_ERR_BUSY = 1,
    IRR_UPDATE_ERR_ROLE = 2,
    IRR_UPDATE_ERR_VERSION = 3,
    IRR_UPDATE_ERR_LENGTH = 4,
    IRR_UPDATE_ERR_HASH = 5,
    IRR_UPDATE_ERR_STATE = 6,
    IRR_UPDATE_ERR_MAINTENANCE = 7,
    IRR_UPDATE_ERR_UNAVAILABLE = 8,
    IRR_UPDATE_ERR_MEDIA = 9
} irr_update_status_t;

typedef struct {
    uint32_t role;    /* irr_update_role_t of the image target */
    uint32_t version;
    uint32_t length;  /* image length in bytes */
    uint32_t hash;    /* CRC32 over the image bytes */
} irr_manifest_t;

typedef struct {
    irr_config_store_t *store;
    irr_media_t *media;
    uint32_t stage_off;   /* staging region offset on the medium */
    uint32_t stage_size;  /* staging region size in bytes */
    uint32_t role;        /* this device's role */
    bool role_updatable;  /* false -> UNAVAILABLE update path */
    bool maintenance;     /* maintenance ownership must be held */

    irr_manifest_t manifest;
    uint32_t received; /* durable progress in bytes */
    uint32_t running_hash;
    irr_update_state_t state;
} irr_update_t;

void irr_update_init(irr_update_t *u, irr_config_store_t *store, irr_media_t *media,
                     uint32_t stage_off, uint32_t stage_size, uint32_t role,
                     bool role_updatable);

/* Load durable progress; recompute the running hash over the staged bytes. */
void irr_update_recover(irr_update_t *u);

/* Declare maintenance ownership (required to begin a transfer). */
void irr_update_set_maintenance(irr_update_t *u, bool held);

/* Begin a transfer with a manifest. Validates role/version/length and persists
 * the durable progress record. Returns IRR_UPDATE_OK or a rejection code. */
int irr_update_begin(irr_update_t *u, const irr_manifest_t *m);

/* Stage the next chunk at the current offset; advances durable progress. */
int irr_update_chunk(irr_update_t *u, const uint8_t *data, uint32_t len);

/* Verify received length and content hash; -> VERIFIED (or REJECTED on hash). */
int irr_update_finalize(irr_update_t *u);

/* Atomically commit activation; only from VERIFIED. */
int irr_update_activate(irr_update_t *u);

/* Discard the staged image and clear durable progress. */
void irr_update_reject(irr_update_t *u);

irr_update_state_t irr_update_state(const irr_update_t *u);
uint32_t irr_update_received(const irr_update_t *u);

/* True while an update is in progress (outputs must stay safe/inhibited). */
bool irr_update_in_progress(const irr_update_t *u);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_UPDATE_H */
