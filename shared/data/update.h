#ifndef IRR_SHARED_DATA_UPDATE_H
#define IRR_SHARED_DATA_UPDATE_H

/**
 * @file update.h
 * @brief Host update and recovery workflow (S16), shared C11 over the S07
 *        primitives.
 *
 * @req SYS-T-012
 *
 * A chunked image transfer with durable progress and explicit activation
 * states. A manifest declares the target role, version, length and content
 * hash; chunks are staged to a fixed media region and progress is persisted to
 * the two-slot store so an interruption at any chunk/erase/activation boundary
 * resumes instead of running a partial image. A wrong role/version/length/hash
 * is rejected and the staged image is discarded. Per-role capability is
 * explicit: fixed-hardware roles report UNAVAILABLE rather than silently
 * succeeding.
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

/** @brief Update state-blob version. */
#define IRR_UPDATE_VERSION 1u
/** @brief Encoded durable update-state blob size in bytes. */
#define IRR_UPDATE_STATE_BLOB_SIZE 21u

/** @brief Firmware image target roles. */
typedef enum {
    IRR_UPDATE_ROLE_PC = 0,      /**< Pressure controller. */
    IRR_UPDATE_ROLE_VC = 1,      /**< Valve controller. */
    IRR_UPDATE_ROLE_WC_CCU = 2,  /**< WC central control unit. */
    IRR_UPDATE_ROLE_WC_PSU = 3,  /**< WC power supply unit. */
    IRR_UPDATE_ROLE_COUNT = 4    /**< Number of roles. */
} irr_update_role_t;

/** @brief Update lifecycle state. */
typedef enum {
    IRR_UPDATE_ST_IDLE = 0,        /**< No transfer. */
    IRR_UPDATE_ST_STAGING = 1,     /**< Receiving chunks. */
    IRR_UPDATE_ST_ACTIVE = 2,      /**< Image activated. */
    IRR_UPDATE_ST_VERIFIED = 3,    /**< Finalize passed, awaiting activation. */
    IRR_UPDATE_ST_REJECTED = 4,    /**< Rejected, awaiting next begin. */
    IRR_UPDATE_ST_UNAVAILABLE = 5  /**< Update unsupported for this role. */
} irr_update_state_t;

/** @brief Update operation result codes. */
typedef enum {
    IRR_UPDATE_OK = 0,               /**< Success. */
    IRR_UPDATE_ERR_BUSY = 1,         /**< Transfer already running. */
    IRR_UPDATE_ERR_ROLE = 2,         /**< Wrong target role. */
    IRR_UPDATE_ERR_VERSION = 3,      /**< Unsupported version. */
    IRR_UPDATE_ERR_LENGTH = 4,       /**< Length out of range/mismatch. */
    IRR_UPDATE_ERR_HASH = 5,         /**< Content hash mismatch. */
    IRR_UPDATE_ERR_STATE = 6,        /**< Operation invalid in this state. */
    IRR_UPDATE_ERR_MAINTENANCE = 7,  /**< Maintenance ownership not held. */
    IRR_UPDATE_ERR_UNAVAILABLE = 8,  /**< Role cannot be updated. */
    IRR_UPDATE_ERR_MEDIA = 9         /**< Media I/O failure. */
} irr_update_status_t;

/** @brief Update image manifest. */
typedef struct {
    uint32_t role;    /**< irr_update_role_t of the image target. */
    uint32_t version; /**< Image version. */
    uint32_t length;  /**< Image length in bytes. */
    uint32_t hash;    /**< CRC-32 over the image bytes. */
} irr_manifest_t;

/** @brief Update workflow state. */
typedef struct {
    irr_config_store_t *store; /**< Durable progress store. */
    irr_media_t *media;        /**< Staging media. */
    uint32_t stage_off;        /**< Staging region offset. */
    uint32_t stage_size;       /**< Staging region size. */
    uint32_t role;             /**< This device's role. */
    bool role_updatable;       /**< false selects the UNAVAILABLE path. */
    bool maintenance;          /**< Maintenance ownership is held. */

    irr_manifest_t manifest;   /**< Active manifest. */
    uint32_t received;         /**< Durable progress in bytes. */
    uint32_t running_hash;     /**< Running CRC-32 over staged bytes. */
    irr_update_state_t state;  /**< Current state. */
} irr_update_t;

/**
 * @brief Initialise the update workflow.
 * @param u              Update state.
 * @param store          Durable progress store.
 * @param media          Staging media.
 * @param stage_off      Staging region offset.
 * @param stage_size     Staging region size.
 * @param role           This device's role.
 * @param role_updatable Whether this role supports updates.
 */
void irr_update_init(irr_update_t *u, irr_config_store_t *store, irr_media_t *media,
                     uint32_t stage_off, uint32_t stage_size, uint32_t role,
                     bool role_updatable);

/**
 * @brief Load durable progress and recompute the running hash.
 * @param u  Update state.
 */
void irr_update_recover(irr_update_t *u);

/**
 * @brief Declare maintenance ownership (required to begin a transfer).
 * @param u     Update state.
 * @param held  Whether maintenance ownership is held.
 */
void irr_update_set_maintenance(irr_update_t *u, bool held);

/**
 * @brief Begin a transfer with a manifest.
 *
 * Validates role/version/length and persists the durable progress record.
 *
 * @param u  Update state.
 * @param m  Manifest.
 * @return   @ref IRR_UPDATE_OK or a rejection code.
 */
int irr_update_begin(irr_update_t *u, const irr_manifest_t *m);

/**
 * @brief Stage the next chunk at the current offset and advance durable progress.
 * @param u     Update state.
 * @param data  Chunk bytes.
 * @param len   Chunk length.
 * @return      @ref IRR_UPDATE_OK or an error.
 */
int irr_update_chunk(irr_update_t *u, const uint8_t *data, uint32_t len);

/**
 * @brief Verify received length and content hash.
 * @param u  Update state.
 * @return   @ref IRR_UPDATE_OK (state VERIFIED) or an error (REJECTED on hash).
 */
int irr_update_finalize(irr_update_t *u);

/**
 * @brief Atomically commit activation (only from VERIFIED).
 * @param u  Update state.
 * @return   @ref IRR_UPDATE_OK or an error.
 */
int irr_update_activate(irr_update_t *u);

/**
 * @brief Discard the staged image and clear durable progress.
 * @param u  Update state.
 */
void irr_update_reject(irr_update_t *u);

/**
 * @brief Current update state.
 * @param u  Update state.
 * @return   State.
 */
irr_update_state_t irr_update_state(const irr_update_t *u);

/**
 * @brief Durable bytes received.
 * @param u  Update state.
 * @return   Received byte count.
 */
uint32_t irr_update_received(const irr_update_t *u);

/**
 * @brief Test whether an update is in progress.
 * @param u  Update state.
 * @return   true while outputs must stay safe/inhibited.
 */
bool irr_update_in_progress(const irr_update_t *u);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_UPDATE_H */
