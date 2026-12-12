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
 * bytes. Tombstones retain ID/revision and zero other fields.
 *
 * Schema 2 reuses the same layout but byte 6 is the grouped outlet bitmask
 * (bit N = outlet N) and byte 7 is the configured enable flag (0 = off,
 * 1 = on). Recovery accepts schema 1 (byte 6 is a single outlet, byte 7 is
 * reserved zero) and migrates to a single-bit mask with enabled=1. Only
 * single-bit masks are admitted until grouped actuation lands; multi-outlet
 * masks are rejected, never reinterpreted as a single outlet.
 *
 * Schema 3 appends the manual policy: 121 manual_dose_ul u64, 129 manual_basis
 * u8, 130 manual_max_runtime_us i64 (138 bytes total). Recovery accepts schema
 * 1/2 (121 bytes) and rewrites as schema 3 on the next commit; the manual
 * policy defaults to zero (absent), which blocks a manual Start.
 *
 * Schema 4 appends multiple start times: 138 start_count u8, 139..141
 * extra_hour[3], 142..144 extra_minute[3] (145 bytes total). Recovery accepts
 * schema 1/2/3 and rewrites as schema 4 on the next commit; the extra start
 * times default to absent (start_count = 1, hour:minute is the only start).
 *
 * Schema 5 appends the soil calibration reference: 145 soil_calibration_revision
 * u32 (149 bytes total). Recovery accepts schema 1/2/3/4 and rewrites as schema
 * 5 on the next commit; older records decode with revision 0 (explicitly
 * uncalibrated). A nonzero revision names a per-sensor calibration record in the
 * operation journal and must match that zone's soil serial when validated.
 *
 * Schema 6 appends the campaign elapsed cap: 149 campaign_max_elapsed_s u32
 * (153 bytes total). Zero disables the cap; 1..UINT32_MAX-2 are the valid finite
 * seconds, and the cap must be at least the configured soak. UINT32_MAX-1 and
 * UINT32_MAX are reserved/rejected. Recovery accepts schema 1..5 and decodes the
 * cap as 0 (disabled), rewriting as schema 6 on the next commit.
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
/** @brief Encoded configuration payload size in bytes (schema 1/2). */
#define IRR_CONFIG_SERVICE_PAYLOAD_SIZE 121u
/** @brief Encoded configuration payload size in bytes (schema 3, with manual policy). */
#define IRR_CONFIG_SERVICE_MANUAL_PAYLOAD_SIZE 138u
/** @brief Encoded configuration payload size in bytes (schema 4, with multiple start times). */
#define IRR_CONFIG_SERVICE_SCHEDULE_PAYLOAD_SIZE 145u
/** @brief Encoded configuration payload size in bytes (schema 5, with soil calibration revision). */
#define IRR_CONFIG_SERVICE_CALIBRATION_PAYLOAD_SIZE 149u
/** @brief Encoded configuration payload size in bytes (schema 6, with campaign elapsed cap). */
#define IRR_CONFIG_SERVICE_ELAPSED_PAYLOAD_SIZE 153u
/** @brief Framed configuration record size in bytes. */
#define IRR_CONFIG_SERVICE_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + IRR_CONFIG_SERVICE_ELAPSED_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)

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
    uint8_t outlet_mask;         /**< Grouped outlet bitmask (bit N = outlet N); single bit until grouped actuation. */
    uint8_t enabled;             /**< Configured ON/OFF (0 = off, 1 = on); effective enable inherits the line state. */
    irr_network_type_t network;  /**< Hydraulic network type. */
    irr_config_policy_t policy;  /**< Trigger policy. */
    irr_config_basis_t basis;    /**< Dose accounting basis. */
    uint64_t dose_ul;            /**< Per-zone or per-plant dose. */
    irr_recurrence_t recurrence; /**< Schedule (SCHEDULE policy). */
    irr_moisture_config_t moisture; /**< Limits; input dose ignored on output. */
    irr_time_us max_runtime_us;  /**< Maximum runtime bound. */
    uint64_t volume_limit_ul;    /**< Configured ceiling, not an actuation permit. */
    uint64_t manual_dose_ul;     /**< Manual trigger dose (schema 3). */
    irr_config_basis_t manual_basis; /**< Manual dose accounting basis. */
    irr_time_us manual_max_runtime_us; /**< Manual hard maximum runtime. */
    uint32_t soil_calibration_revision; /**< Soil calibration reference (schema 5); 0 = uncalibrated. */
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

/** @brief Normalize one zone exactly as import/upsert persistence does.
 * Requires an explicit nonzero ID and the same shape/limits as a saved edit.
 * Pure: no journal, ID, revision or snapshot side effect. */
bool irr_config_zone_normalize(const irr_config_zone_t *in, irr_config_zone_t *out);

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

/** @brief Stable diff field classes, in serialized-name order. */
typedef enum {
    IRR_CONFIG_DIFF_PC_SERIAL = 0,   /**< pc_serial. */
    IRR_CONFIG_DIFF_VC_SERIAL,       /**< vc_serial. */
    IRR_CONFIG_DIFF_SOIL_SERIAL,     /**< soil_serial. */
    IRR_CONFIG_DIFF_OUTLET,          /**< outlet. */
    IRR_CONFIG_DIFF_PLANT_COUNT,     /**< plant_count. */
    IRR_CONFIG_DIFF_NETWORK,         /**< network. */
    IRR_CONFIG_DIFF_ENABLED,         /**< enabled. */
    IRR_CONFIG_DIFF_POLICY,          /**< policy. */
    IRR_CONFIG_DIFF_BASIS,           /**< basis. */
    IRR_CONFIG_DIFF_DOSE,            /**< dose_ul. */
    IRR_CONFIG_DIFF_RECURRENCE,      /**< recurrence (all members). */
    IRR_CONFIG_DIFF_MOISTURE,        /**< moisture limits (derived dose excluded). */
    IRR_CONFIG_DIFF_MAX_RUNTIME,     /**< max_runtime_us. */
    IRR_CONFIG_DIFF_VOLUME_LIMIT,    /**< volume_limit_ul. */
    IRR_CONFIG_DIFF_MANUAL_DOSE,     /**< manual_dose_ul. */
    IRR_CONFIG_DIFF_MANUAL_BASIS,    /**< manual_basis. */
    IRR_CONFIG_DIFF_MANUAL_RUNTIME,  /**< manual_max_runtime_us. */
    IRR_CONFIG_DIFF_SOIL_CALIBRATION_REVISION, /**< soil_calibration_revision. */
    IRR_CONFIG_DIFF_FIELD_COUNT      /**< Number of field classes. */
} irr_config_diff_field_t;

/** @brief One changed zone assignment and its changed field classes. */
typedef struct {
    uint64_t id;    /**< Stable zone ID. */
    uint32_t fields; /**< Bitmask of irr_config_diff_field_t. */
} irr_config_diff_change_t;

/**
 * @brief Bounded, read-only classification of a candidate against current.
 *
 * IDs are sorted ascending in every array. At most
 * IRR_CONFIG_SERVICE_MAX_ZONES entries fit each list, matching the service
 * bound. Classification normalizes but never reserves IDs, advances revisions,
 * validates against commissioning, or writes media.
 */
typedef struct {
    uint32_t added_count, removed_count, changed_count;
    uint64_t added[IRR_CONFIG_SERVICE_MAX_ZONES];   /**< IDs only in candidate. */
    uint64_t removed[IRR_CONFIG_SERVICE_MAX_ZONES]; /**< IDs only in current. */
    irr_config_diff_change_t changed[IRR_CONFIG_SERVICE_MAX_ZONES]; /**< Same ID, new fields. */
} irr_config_diff_t;

/** @brief Stable serialized name of a diff field class, or NULL when out of range. */
const char *irr_config_diff_field_name(unsigned field);

/**
 * @brief Classify a candidate zone set against an authoritative snapshot.
 *
 * Pure and bounded; the candidate has no ID allocation or CAS side effects.
 * Returns false for NULL arguments, over-bound counts, or a snapshot/candidate
 * that does not normalize. On failure @p out is cleared.
 */
bool irr_config_diff_apply(irr_config_diff_t *out,
    const irr_config_snapshot_t *current, const irr_config_zone_t *candidate,
    uint32_t count);

/** Pure whole-candidate import validation result. Strings are stable tokens.
 * Explicit nonzero IDs are required; no ID is reserved and the snapshot, journal,
 * revision, arming and admission state are unchanged. @c diff is populated only
 * when @c valid is true. */
typedef struct {
    bool valid;
    uint64_t revision;
    uint32_t count;
    const char *field, *reason;
    irr_config_diff_t diff;
} irr_config_import_validation_t;

/**
 * @brief Validate a complete candidate zone set for import without committing.
 *
 * Requires an authoritative service and the current revision CAS. Rejects more
 * than IRR_CONFIG_SERVICE_MAX_ZONES candidates, duplicate IDs, invalid shapes,
 * routes that conflict inside the candidate set, and candidates refused by the
 * owner capability callback. Existing IDs do not have to match the current set.
 *
 * @param s                 Service.
 * @param zones             Candidate zones, or NULL when count is zero.
 * @param count             Candidate count.
 * @param expected_revision Expected current revision.
 * @param out               Receives the result; unchanged status is not authority.
 * @return                  Status code; IRR_CONFIG_OK also covers valid=false.
 */
irr_config_status_t irr_config_import_validate(const irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected_revision,
    irr_config_import_validation_t *out);

/**
 * @brief Atomically replace the whole zone set from a validated import.
 *
 * Runs the same validation as irr_config_import_validate (normalization,
 * duplicate IDs, binding conflicts and the commissioning callback) and then
 * preflights journal capacity for one STAGE frame per candidate plus one COMMIT
 * frame before any callback or write. The pre-commit callback is invoked for
 * every affected scope (removals, changes and additions); any refusal returns
 * IRR_CONFIG_BUSY with no append. STAGE frames carry revision
 * @p expected_revision + 1 and become visible only after the COMMIT frame is
 * appended and synced. Absent zones are removed. A failed append leaves the
 * published snapshot unchanged (the journal may remain fenced until recovery);
 * recovery ignores an uncommitted staged prefix. On success the published
 * revision is @p expected_revision + 1 and the high-water mark never decreases.
 *
 * @param s                  Service.
 * @param zones              Candidate zones, or NULL when count is zero.
 * @param count              Candidate count.
 * @param expected_revision  Expected current revision (CAS).
 * @param out_revision       Receives the committed revision; unchanged on failure.
 * @return                   Status code.
 */
irr_config_status_t irr_config_service_import_commit(irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected_revision,
    uint64_t *out_revision);

/**
 * @brief Commit an already-preflighted whole-candidate import.
 *
 * Performs the same CAS, validation, capacity and staged STAGE/COMMIT
 * publication as irr_config_service_import_commit, but never invokes the
 * per-zone @c prepare callback. The caller must have validated exactly this
 * candidate set, staged every new projection in the watering loop, and
 * disarmed/prepared every affected PC/VC scope before calling. On success the
 * published revision is @p expected_revision + 1 and the high-water mark never
 * decreases. On a pre-append refusal the published snapshot is unchanged; a
 * failed append may fence the journal and leave only an uncommitted prefix,
 * which recovery ignores.
 *
 * @param s                  Service.
 * @param zones              Candidate zones, or NULL when count is zero.
 * @param count              Candidate count.
 * @param expected_revision  Expected current revision (CAS).
 * @param out_revision       Receives the committed revision; unchanged on failure.
 * @return                   Status code.
 */
irr_config_status_t irr_config_service_import_commit_prepared(irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected_revision,
    uint64_t *out_revision);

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
