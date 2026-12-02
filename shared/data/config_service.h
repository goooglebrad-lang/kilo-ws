#ifndef IRR_SHARED_DATA_CONFIG_SERVICE_H
#define IRR_SHARED_DATA_CONFIG_SERVICE_H

/**
 * @file config_service.h
 * @brief Durable typed zone-configuration owner over an append-only journal.
 *
 * @req FLS-T-009
 *
 * Single-threaded owner, exclusive stable byte-erasable region. No format,
 * migration, compaction, rollover, anti-rollback, or automatic arming.
 *
 * Schema 1, explicit little endian: 0 schema, 1 update/delete, 2 policy, 3 dose
 * basis, 4 plants, 5 network, 6 outlet, 7 reserved zero; 8 stable ID u64, 16
 * revision u64, 24/28/32 PC/VC/soil serial u32; 36 unscaled dose u64; 44
 * recurrence (17 bytes); 61 moisture limits (44 bytes, derived total dose
 * omitted); 105 runtime i64, 113 volume ceiling u64. Journal framing makes 136
 * bytes. Tombstones retain ID/revision and zero other fields. Caller-owned
 * regions need schema migration before reinterpretation.
 */

#include <stdbool.h>
#include <stdint.h>
#include "shared/control/journal.h"
#include "shared/control/moisture.h"
#include "shared/control/scheduler.h"
#include "shared/control/zone.h"
#include "shared/comm/sha256.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Logical zones: up to 32 VCs plus VC-less PC outlets, not extra devices. */
#define IRR_CONFIG_SERVICE_MAX_ZONES 36u
/** @brief Encoded configuration payload size in bytes. */
#define IRR_CONFIG_SERVICE_PAYLOAD_SIZE 121u
/** @brief Framed configuration record size in bytes. */
#define IRR_CONFIG_SERVICE_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + IRR_CONFIG_SERVICE_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)

/** @brief Zone trigger policy. */
typedef enum {
    IRR_CONFIG_OFF = 0,      /**< Automatic watering disabled. */
    IRR_CONFIG_SCHEDULE = 1, /**< Recurrence schedule. */
    IRR_CONFIG_MOISTURE = 2  /**< Moisture campaign. */
} irr_config_policy_t;

/** @brief Dose accounting basis. */
typedef enum {
    IRR_CONFIG_PER_ZONE = 0, /**< Dose applies to the whole zone. */
    IRR_CONFIG_PER_PLANT = 1 /**< Dose is multiplied by plant count. */
} irr_config_basis_t;

/** @brief One durable zone configuration. */
typedef struct {
    uint64_t id;                 /**< Stable ID; zero requests allocation. */
    uint32_t pc_serial, vc_serial, soil_serial; /**< Bound device serials. */
    uint8_t outlet, plant_count; /**< PC outlet; nonzero group size (power of two for pyramids). */
    irr_network_type_t network;  /**< Hydraulic network type. */
    irr_config_policy_t policy;  /**< Trigger policy. */
    irr_config_basis_t basis;    /**< Dose accounting basis. */
    uint64_t dose_ul;            /**< Per-zone or per-plant dose. */
    irr_recurrence_t recurrence; /**< Schedule (SCHEDULE policy). */
    irr_moisture_config_t moisture; /**< Limits; input dose ignored on output. */
    irr_time_us max_runtime_us;  /**< Maximum runtime bound. */
    uint64_t volume_limit_ul;    /**< Configured ceiling, not an actuation permit. */
} irr_config_zone_t;

/**
 * @brief Validate an identified candidate against permanent commissioned budgets.
 *
 * Uses normal zone validation and the effective per-zone/per-plant dose, not
 * the configured ceiling. Active policies must fit both the rolling cap and
 * capacity minus reserve; equality is allowed. OFF has no dose requirement.
 * Capacity/cap must be finite positive; reserve must be below capacity. Current inventory, ledger
 * usage and admission/arming authority are deliberately not inputs.
 */
bool irr_config_zone_budget_feasible(const irr_config_zone_t *zone,
    uint64_t capacity_ul, uint64_t reserve_ul, uint64_t rolling_cap_ul);

/** @brief Configuration service result codes. */
typedef enum {
    IRR_CONFIG_OK = 0,        /**< Success. */
    IRR_CONFIG_INVALID,       /**< Invalid or inconsistent configuration. */
    IRR_CONFIG_NOT_READY,     /**< Service is not recovered/authoritative. */
    IRR_CONFIG_STALE,         /**< Revision CAS mismatch. */
    IRR_CONFIG_NOT_FOUND,     /**< Zone ID does not exist. */
    IRR_CONFIG_CAPACITY,      /**< Zone capacity exceeded. */
    IRR_CONFIG_EXHAUSTED,     /**< Durable sequence/generation exhausted. */
    IRR_CONFIG_BUSY,          /**< Owner is busy. */
    IRR_CONFIG_FULL,          /**< Durable region is full. */
    IRR_CONFIG_IO            /**< Media I/O failure. */
} irr_config_status_t;

/**
 * @brief Validate a candidate zone against live commissioning/capabilities.
 *
 * Checks the current commissioning/capabilities/topology, including supported
 * physical shape and caller-owned binding constraints. Recovery calls it only
 * on final live states, never historical bindings. This callback must be pure:
 * draft inspection and save share it, and neither may alter owner/media state.
 *
 * @param ctx   Caller context.
 * @param zone  Candidate zone.
 * @return      true when admissible.
 */
typedef bool (*irr_config_validate_fn)(void *ctx, const irr_config_zone_t *zone);

/**
 * @brief Disarm the old/new scope before a mutation is committed.
 *
 * Must return true only after the affected old/new scope is disarmed; NULL
 * denotes creation/deletion. Duplicate VC bindings, overlapping whole-outlet/VC
 * zones and inconsistent network shapes on one outlet are also rejected by the
 * service. Neither callback may reenter the service.
 *
 * @param ctx       Caller context.
 * @param old_zone  Previous zone, or NULL on creation.
 * @param new_zone  New zone, or NULL on deletion.
 * @return          true when it is safe to commit.
 */
typedef bool (*irr_config_prepare_fn)(void *ctx, const irr_config_zone_t *old_zone,
                                      const irr_config_zone_t *new_zone);

/** @brief Published configuration snapshot. */
typedef struct {
    uint64_t revision, highwater; /**< Current revision and high-water mark. */
    uint32_t count;              /**< Configured zones. */
    bool valid;                  /**< Snapshot is a recovered/committed state. */
    bool ready;                  /**< false means the snapshot is not authority. */
    bool armed;                  /**< Always false; arming is an owner decision. */
    irr_config_zone_t zones[IRR_CONFIG_SERVICE_MAX_ZONES]; /**< Zones. */
} irr_config_snapshot_t;

/** Canonical digest of an authoritative snapshot, sorted by stable zone ID.
 * Uses the existing normalized byte codec, not struct padding or array order.
 * On failure output is unchanged; no snapshot/media/arming state is modified. */
bool irr_config_snapshot_digest(const irr_config_snapshot_t *snapshot,
                                uint8_t out[IRR_SHA256_BYTES]);
/** Domain-separated binding of normalized config and stable qualification facts. */
bool irr_config_checkpoint_digest(const irr_config_snapshot_t *snapshot,
    const uint8_t qualification[IRR_SHA256_BYTES], uint8_t out[IRR_SHA256_BYTES]);

/** @brief Configuration service state. */
typedef struct {
    irr_journal_t journal;       /**< Durable journal. */
    irr_config_snapshot_t snapshot; /**< In-memory authority. */
    irr_config_validate_fn validate; /**< Validation callback. */
    irr_config_prepare_fn prepare;   /**< Pre-commit disarm callback. */
    void *ctx;                   /**< Callback context. */
} irr_config_service_t;

/** Pure diagnostic result. Strings are stable static tokens, not user input.
 * A valid candidate reserves neither an ID nor future save/admission capacity. */
typedef struct {
    bool valid;
    uint64_t revision, effective_dose_ul;
    const char *field, *reason;
    irr_config_zone_t normalized_candidate;
} irr_config_validation_t;

irr_config_status_t irr_config_service_validate(const irr_config_service_t *s,
    const irr_config_zone_t *input, uint64_t expected, irr_config_validation_t *out);

/**
 * @brief Initialise the configuration service.
 * @param s         Service.
 * @param media     Backing media.
 * @param base      Journal region start.
 * @param size      Journal region size.
 * @param validate  Validation callback.
 * @param prepare   Pre-commit callback.
 * @param ctx       Callback context.
 */
void irr_config_service_init(irr_config_service_t *s, irr_media_t *media,
                             uint32_t base, uint32_t size,
                             irr_config_validate_fn validate,
                             irr_config_prepare_fn prepare, void *ctx);

/**
 * @brief Recover the published configuration state.
 *
 * Explicit caller-owned staging avoids a large implicit recovery stack frame.
 * Staging must not alias s->snapshot and is scratch, not published authority.
 *
 * @param s        Service.
 * @param staging  Caller-owned staging snapshot.
 * @return         Status code.
 */
irr_config_status_t irr_config_service_recover(irr_config_service_t *s,
                                               irr_config_snapshot_t *staging);

/**
 * @brief Copy the current snapshot.
 *
 * The copy remains available after an ambiguous write, but @c ready is false.
 *
 * @param s    Service.
 * @param out  Receives the snapshot.
 * @return     true when a snapshot was copied.
 */
bool irr_config_service_snapshot(const irr_config_service_t *s, irr_config_snapshot_t *out);

/**
 * @brief Create or update a zone configuration.
 *
 * CAS is mandatory on every mutation. Nonzero IDs update an existing zone; zero
 * allocates a fresh ID. Outputs are unchanged on failure. Selected policies
 * require recurrence, finite positive runtime within its window, and a finite
 * volume ceiling covering the scaled dose. This is not a lease or PC grant. OFF
 * ignores dose and timing. MOISTURE additionally requires the moisture core's
 * limits and a soil serial. Identical effective updates do not prepare, append,
 * or advance revision.
 *
 * @param s                 Service.
 * @param input             Zone configuration.
 * @param expected          Expected current revision.
 * @param out_id            Receives the zone ID.
 * @param out_revision      Receives the new revision.
 * @return                  Status code.
 */
irr_config_status_t irr_config_service_upsert(irr_config_service_t *s,
    const irr_config_zone_t *zone, uint64_t expected_revision,
    uint64_t *out_id, uint64_t *out_revision);

/**
 * @brief Delete a zone configuration (tombstone).
 * @param s                 Service.
 * @param id                Zone ID.
 * @param expected          Expected current revision.
 * @param out_revision      Receives the new revision.
 * @return                  Status code.
 */
irr_config_status_t irr_config_service_delete(irr_config_service_t *s,
    uint64_t id, uint64_t expected_revision, uint64_t *out_revision);

#ifdef __cplusplus
}
#endif
#endif
