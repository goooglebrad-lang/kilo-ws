#ifndef IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H
#define IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H

/**
 * @file ccu_runtime.h
 * @brief CCU application runtime: the portable WC main cycle.
 * @req WC-T-010
 *
 * Owns the C++ coordinators and the boot-integrity check list and exposes one
 * step() that advances them on a periodic beat. The header is dual C/C++: the
 * C++ class is guarded and a C bridge is what main.c calls.
 */

/*
 * CCU application runtime (S31 Phase C): the portable WC main cycle.
 *
 * Owns the already-tested C++ coordinators (commissioning inventory, device
 * supervisor, watering sequencer, watering loop) and the boot-integrity check
 * list, and exposes one `step()` that advances them on a periodic beat. This is
 * the loop `controllers/wc/ccu/main.c` drives; the bus master (RS-485), network
 * service (lwIP/HTTP) and PSU UART are separate hardware-bound tasks that feed
 * this runtime feedback and apply its returned command.
 *
 * The header is dual C/C++: the C++ class is guarded, and a C bridge (single
 * static instance) is what `main.c` (compiled as C) calls.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "shared/control/clock_authority.h"
#include "shared/data/media.h"
#include "shared/data/config_service.h"

/* Boot-integrity check ids (S14). The durable operation journal is a separate
 * blocking check: identity/config/bus can pass while admission storage is
 * absent, and readiness must not claim otherwise. */
/** @brief Boot check: platform identity self-checks. */
#define IRR_CCU_BOOT_CHECK_IDENTITY 1u
/** @brief Boot check: durable configuration load. */
#define IRR_CCU_BOOT_CHECK_CONFIG 2u
/** @brief Boot check: RS-485 bus availability. */
#define IRR_CCU_BOOT_CHECK_BUS 3u
/** @brief Boot check: durable operation journal availability. */
#define IRR_CCU_BOOT_CHECK_OPERATION_STORE 4u
/** @brief Boot check: interrupted-operation recovery state. */
#define IRR_CCU_BOOT_CHECK_RECOVERY 5u
/** @brief Boot check: control-run guard state. */
#define IRR_CCU_BOOT_CHECK_RUN_GUARD 6u

/* Stable diagnostic reason bits. These describe known inhibits, never permits. */
enum {
    IRR_CCU_READINESS_STORE = 1u << 0,
    IRR_CCU_READINESS_CONFIGURATION = 1u << 1,
    IRR_CCU_READINESS_BOOT = 1u << 2,
    IRR_CCU_READINESS_NOT_OWNED = 1u << 3,
    IRR_CCU_READINESS_FROZEN = 1u << 4,
    IRR_CCU_READINESS_REVOKED = 1u << 5,
    IRR_CCU_READINESS_SUSPENDED = 1u << 6,
    IRR_CCU_READINESS_BUDGET = 1u << 7,
    IRR_CCU_READINESS_CLOCK = 1u << 8,
    IRR_CCU_READINESS_RECOVERY = 1u << 9,
    IRR_CCU_READINESS_RECOVERY_PENDING = 1u << 10,
    IRR_CCU_READINESS_HAZARD = 1u << 11,
    IRR_CCU_READINESS_BUSY = 1u << 12,
    IRR_CCU_READINESS_ZONE_MISSING = 1u << 13,
    IRR_CCU_READINESS_ZONE_UNCOMMISSIONED = 1u << 14,
    IRR_CCU_READINESS_ZONE_DISABLED = 1u << 15,
    IRR_CCU_READINESS_ZONE_UNCONFIGURED = 1u << 16,
    IRR_CCU_READINESS_ZONE_DISARMED = 1u << 17,
    IRR_CCU_READINESS_ZONE_UNREACHABLE = 1u << 18
};

typedef struct {
    uint64_t zone_id; /* Zero means no selected zone. */
    bool exists, commissioned, enabled, configured, armed, reachable;
    uint32_t reasons;
} irr_ccu_zone_readiness_t;

typedef struct {
    bool readable, store_ready, configuration_ready, boot_checks_passed;
    irr_time_us observed_at_us;
    uint64_t effective_revision;
    int store_status;
    bool run_owned, run_frozen, run_revoked, control_suspended;
    bool budget_configured, budget_known, budget_uncertain, budget_ready;
    bool inventory_seen;
    uint64_t inventory_ul; /* Retained ledger inventory, not live hydraulic evidence. */
    bool clock_valid, recovery_required, recovery_commands_pending;
    bool pending_hazards, busy, global_ready;
    bool eligibility_complete, admission_eligible;
    uint32_t reasons;
    irr_ccu_zone_readiness_t selected_zone;
    /* Pure occupancy, not proof of budget/window/hydraulic eligibility. */
    uint32_t queued_count, queue_capacity, admitted_count, admission_capacity;
    bool queue_has_capacity;
} irr_ccu_readiness_t;

#define IRR_CCU_QUEUE_CAPACITY 4u
typedef struct {
    uint64_t id, zone_id, requested_ul;
    uint32_t pc_serial, vc_serial, effective_revision;
    uint8_t outlet, trigger, phase, position;
    irr_time_us deadline_us, not_before_us, window_close_us;
    int64_t civil_open_epoch_s, civil_close_epoch_s;
    bool deadline_observation_valid, deadline_reached;
    irr_time_us remaining_at_observation_us;
} irr_ccu_queue_entry_t;

/* Fixed owner-thread copy. Monotonic values belong to this live owner's run,
 * not retained history. Civil epoch values encode LOCAL calendar components
 * with the configured fixed offset, not UTC timestamps. Civil 0/0 = absent;
 * a present pair can open at epoch zero. */
typedef struct {
    uint8_t authority[16];
    uint64_t run_token, effective_revision, clock_generation;
    uint32_t boot_id, waiting_count, durable_live_count;
    irr_time_us observed_at_us;
    int16_t fixed_offset_min;
    bool monotonic_valid, clock_valid, store_ready, store_fenced;
    bool run_owned, run_frozen, run_revoked, control_suspended;
    bool recovery_required, recovery_commands_pending, active_present;
    irr_ccu_queue_entry_t active, waiting[IRR_CCU_QUEUE_CAPACITY];
} irr_ccu_queue_snapshot_t;

typedef enum {
    IRR_CCU_CANCEL_QUEUED_COMMITTED = 0,
    IRR_CCU_CANCEL_QUEUED_NOT_QUEUED,
    IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED,
    IRR_CCU_CANCEL_QUEUED_UNAVAILABLE,
    IRR_CCU_CANCEL_QUEUED_COMMIT_UNKNOWN
} irr_ccu_cancel_queued_result_t;

typedef enum {
    IRR_CCU_PREVIEW_OCCURRENCE = 0,
    IRR_CCU_PREVIEW_INVALID_CLOCK,
    IRR_CCU_PREVIEW_OFF,
    IRR_CCU_PREVIEW_MOISTURE,
    IRR_CCU_PREVIEW_PENDING_SCAN,
    IRR_CCU_PREVIEW_NO_OCCURRENCE
} irr_ccu_preview_reason_t;

/* Owner-thread diagnostic only, never admission or sensor eligibility evidence.
 * Epoch fields are UTC seconds and meaningful only when has_occurrence is true. */
typedef struct {
    uint64_t zone_id, revision, effective_revision;
    irr_config_policy_t policy;
    irr_ccu_preview_reason_t reason;
    bool has_occurrence;
    int64_t occurrence_utc_epoch_s, window_close_utc_epoch_s;
} irr_ccu_policy_preview_t;

typedef struct {
    uint64_t zone_id, revision, effective_revision, effective_dose_ul;
    uint32_t plant_multiplier;
    irr_config_zone_t zone;
    /* 0 unavailable, 1 disabled, 2 clock unavailable, 3 start unknown, 4 known. */
    unsigned elapsed_status;
    int64_t elapsed_s, observed_local_epoch_s, campaign_start_local_epoch_s;
} irr_ccu_config_explanation_t;

#ifdef __cplusplus

#include "controllers/wc/ccu/check_coordinator.h"
#include "controllers/wc/ccu/watering_loop.h"
#include "controllers/wc/ccu/wc_coordinator.h"
#include "shared/control/quality.h"
#include "shared/data/operation_store.h"
#include "shared/data/operation_query.h"
#include "shared/data/clock_store.h"
#include "shared/data/line_store.h"
#include "shared/data/config_service.h"

namespace irr {
namespace wc {

/**
 * @brief Owns the portable WC coordinators and advances them on a periodic beat.
 *
 * Thread assumption: methods are called from the owner task; the C bridge is a
 * single static instance with no heap allocation.
 */
class CcuRuntime {
public:
    /**
     * @brief Construct the runtime with all coordinators and boot checks.
     *
     * No storage medium is attached at construction, so admission and
     * irreversible dispatch remain disabled until configureOperationStore()
     * recovers one.
     */
    CcuRuntime();
    CcuRuntime(const CcuRuntime &) = delete;
    CcuRuntime &operator=(const CcuRuntime &) = delete;
    CcuRuntime(CcuRuntime &&) = delete;
    CcuRuntime &operator=(CcuRuntime &&) = delete;

    /* Boot-integrity checks: record per-subsystem evidence, then finalize. */
    /**
     * @brief Record one boot-integrity check result.
     * @param id      Boot check id (one of @c IRR_CCU_BOOT_CHECK_*).
     * @param pass    Whether the check passed.
     * @param now_us  Current monotonic instant.
     */
    void recordBootCheck(uint32_t id, bool pass, irr_time_us now_us);
    /**
     * @brief Derive live storage/gate checks and finalize readiness.
     * @param now_us  Current monotonic instant.
     * @return        true when every blocking check passed.
     */
    bool bootReady(irr_time_us now_us);

    /* Trusted durable provisioning input OUTSIDE this replaceable journal.
     * No default, extraction from journal bytes, or replacement in a configured
     * owner. Identical publication is idempotent. */
    /**
     * @brief Publish the trusted durable storage identity.
     *
     * @param identity  Provisioned identity.
     * @return          true when configured or already identical; false on an
     *                  invalid identity or while work is live.
     */
    bool configureStorageIdentity(const irr_operation_store_identity_t &identity);
    /* Explicit externally qualified profile, installed before journal recovery.
     * Provisioning permission never implies inventory or cold run authority. */
    bool configureBudgetProfile(const irr_operation_budget_profile_t &profile, bool explicit_provision);
    irr_operation_store_status_t reconcileBudgetInventory(uint64_t water_ul,
        irr_time_us now_us, bool explicit_provision);
    bool budgetSnapshot(irr_budget_t &out) const;
    bool budgetProfile(irr_operation_budget_profile_t &out) const;
    bool budgetReady() const;
    bool configureCommonMeter(bool qualified);
    bool configureFlowObservation(irr_time_us quiet_us, irr_time_us max_age_us);
    /* Explicit first-run enable intent on a newly provisioned identity-only
     * journal, not automatic startup. Does not bypass hardware/boot checks.
     * Bound idle crashed runs use recoverIdleRun, then a separate explicit OPEN. */
    /**
     * @brief Explicit first-run control enable intent.
     *
     * Does not bypass hardware or boot checks, and never resumes an older open
     * run.
     *
     * @param now_us  Current monotonic instant.
     * @return        true when the run is enabled or already running.
     */
    bool beginControlRun(irr_time_us now_us);
    enum class CleanRunResult : uint8_t {
        Ok, Busy, NotOwned, Revoked, Storage, Configuration, Qualification,
        Clock, Budget, Recovery, Hazard, MissingSession, StaleSession,
        Quiescence, DesiredDisabled, Readiness
    };
    using FreshSessionEvidence = WateringCoordinator::FreshSessionEvidence;
    bool configureCleanQualification(const uint8_t digest[32]);
    bool noteFreshSession(const FreshSessionEvidence &evidence);
    /* Busy rejection does not cancel work. Once close starts, freeze is sticky
     * even on storage ambiguity. Success relinquishes ownership and disarms.
     * open(false) is automatic eligibility only, honoring persisted intent;
     * open(true) is explicit enable. Both require new qualified session facts. */
    CleanRunResult closeCleanRun(bool desired_enable_on_restart, irr_time_us now_us);
    CleanRunResult openCleanRun(bool explicit_enable, irr_time_us now_us);
    CleanRunResult recoverIdleRun(uint64_t expected_run_token,
        uint64_t expected_operation_highwater, irr_time_us now_us);
    bool cleanRunFrozen() const { return clean_frozen_; }
    bool cleanCheckpointDigest(uint8_t digest[32]) const;
    /**
     * @brief True when control is suspended by revocation or run guard.
     * @return true when control run is suspended.
     */
    bool controlSuspended() const {
        return run_revoked_ || irr_operation_store_control_suspended(&operation_store_);
    }

    /* Source/role/phase filter plus operation correlation for PC status. A PC
     * report with no ID or with an ID other than the active operation is
     * rejected. Session/transaction correlation remains a separate concern. */
    /**
     * @brief Check whether a bus status message may be accepted.
     *
     * Applies source/role/phase filtering and operation correlation.
     *
     * @param address       Source bus address.
     * @param message_type  Message type.
     * @param operation_id  Operation named by the message, if any.
     * @return              true when the message is accepted.
     */
    bool acceptsStatusFrom(uint32_t address, uint8_t message_type,
                           irr_operation_id_t operation_id =
                               IRR_OPERATION_ID_NONE) const;

    /**
     * @brief Configure clock authority limits and fixed offset.
     * @param max_holdover_us  Maximum holdover duration.
     * @param max_error_us     Maximum accepted time error.
     * @param fixed_offset_min Fixed local UTC offset in minutes.
     * @return                 true when applied (and persisted if attached).
     */
    bool configureClock(irr_time_us max_holdover_us, uint64_t max_error_us,
                        int16_t fixed_offset_min);
    /**
     * @brief Apply a UTC time sample from @p source.
     * @param source     Time source.
     * @param utc        UTC calendar sample.
     * @param now_us     Current monotonic instant.
     * @param error_us   Sample uncertainty.
     * @param drift_ppm  Estimated drift in ppm.
     * @return           true when applied (and persisted if attached).
     */
    bool syncClock(irr_clock_source_t source, const irr_calendar_t &utc,
                   irr_time_us now_us, uint64_t error_us, uint64_t drift_ppm);
    /**
     * @brief Record a platform reset.
     * @param boot_id  Boot identifier.
     * @param reason   Reset reason.
     */
    void noteReset(uint32_t boot_id, irr_clock_reset_reason_t reason);
    /* Raw retained context for diagnostics; use clockSnapshot() for owner-level
     * validity, which also includes an attached persistence fence. */
    /**
     * @brief Raw retained clock context, for diagnostics only.
     * @return Reference to the clock authority context.
     */
    const irr_clock_authority_t &clock() const { return clock_; }
    /* Optional injected checkpoint region, attached once before clock edits or
     * live work. Caller owns media lifetime and disjoint layout. Recovery restores
     * context only, never a valid UTC sample. An initial attachment is sticky:
     * failed storage cannot silently fall back to volatile calendar authority.
     * No product address/layout, compaction or recovery/re-enable is invented. */
    /**
     * @brief Attach an optional clock checkpoint region once.
     *
     * Caller owns media lifetime and the layout must not overlap other regions.
     * Recovery restores context only, never a valid UTC sample.
     *
     * @param media        Media object.
     * @param base_off     Region base offset.
     * @param region_size  Region size.
     * @return             true when attached and recovered.
     */
    bool configureClockStore(irr_media_t *media, uint32_t base_off, uint32_t region_size);

    /** Attach a durable serial-bound line-enable store. Empty/legacy stores
     * recover with all lines OFF and require external explicit reconciliation.
     * Attachment never enrolls identities or imports slot masks. */
    bool configureLineStore(irr_media_t *media, uint32_t base_off, uint32_t region_size);

    /** Disable one line (outlet) on a PC, persist it, and request stop/cancel of
     * any active/queued operation on that line. Returns false when the store is
     * not attached or the serial/line is unknown. Failed persistence still
     * requests stop/cancel for matching admitted work, even while fenced. */
    bool disableLine(uint32_t pc_serial, uint8_t line, irr_time_us now_us);

    /** Re-enable one line and persist. ON restores configured eligibility only;
     * it never re-arms a device or clears a suspension. Returns false when the
     * store is not attached or the commissioned serial/line is not enrolled.
     * Never reconciles legacy state or auto-enrolls a replacement PC. */
    bool enableLine(uint32_t pc_serial, uint8_t line);

    /** Attach once, before installing any loop entries. Caller supplies scratch
     * recovery storage and commissioning/capability qualification (including
     * soil calibration, supported shape and physical split uncertainty).
     * Stable IDs must already have explicit CommissioningCoordinator bindings.
     * Attachment is sticky; failed recovery/commit requires reconciliation on
     * a fresh owner, never a volatile fallback. No call arms any device.
     * Media/callback context must outlive the owner; callbacks cannot reenter.
     * Use one stable media identity for each physical medium (unrelated backend
     * wrappers cannot prove disjointness). Admission revisions remain uint32_t;
     * unrepresentable revisions are rejected rather than narrowed. */
    irr_config_status_t configureConfigurationStore(irr_media_t *media,
        uint32_t base_off, uint32_t region_size, irr_config_snapshot_t &staging,
        irr_config_validate_fn validate, void *ctx, irr_time_us now_us);
    irr_config_status_t upsertZoneConfiguration(const irr_config_zone_t &zone,
        uint64_t expected_revision, uint64_t &id, uint64_t &revision,
        irr_time_us now_us);
    irr_config_status_t deleteZoneConfiguration(uint64_t id,
        uint64_t expected_revision, uint64_t &revision, irr_time_us now_us);
    bool configurationSnapshot(irr_config_snapshot_t &out) const;
    irr_config_status_t validateZoneConfiguration(const irr_config_zone_t &zone,
        uint64_t expected_revision, irr_config_validation_t &out) const;
    /* Pure whole-candidate import validation; never reserves IDs or commits. */
    irr_config_status_t validateImportedConfiguration(const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected_revision,
        irr_config_import_validation_t &out) const;
    /* Whole-candidate import: preflight every projection, loop transaction,
     * disarm and one rebind WAL, then durably commit the staged generation and
     * publish it in one owner step. A post-commit publish failure freezes
     * configuration authority and disarms the committed set; the durable
     * generation is never rolled back. The overload without @p now_us uses the
     * last configuration operation instant. */
    irr_config_status_t importZoneConfigurationAtomic(const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected_revision, uint64_t &out_revision);
    irr_config_status_t importZoneConfigurationAtomic(const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected_revision, uint64_t &out_revision,
        irr_time_us now_us);
    irr_config_status_t explainZoneConfiguration(uint64_t zone_id,
        uint64_t expected_revision, irr_time_us now_us, irr_ccu_config_explanation_t &out) const;
    /* Pure persisted-zone preview. Caller supplies actual monotonic owner time,
     * not a client timestamp; no draft, clock synchronization or policy advance. */
    irr_config_status_t previewZoneConfiguration(uint64_t zone_id,
        uint64_t expected_revision, irr_time_us now_us,
        irr_ccu_policy_preview_t &out) const;
    bool configurationReady() const {
        return config_attached_ && config_service_.snapshot.ready && config_effective_;
    }
    uint64_t effectiveConfigurationRevision() const { return config_effective_revision_; }
    /* Pure projection of a normalized, recovered configuration document over
     * supplied commissioning bindings. Does not arm or publish any state. */
    static bool projectConfiguration(const irr_config_zone_t &zone, uint64_t revision,
        const CommissioningCoordinator &commissioning, WateringEntry &entry);
    irr_operation_store_status_t startClientOperation(irr_zone_id_t zone_id,
        uint64_t expected_revision, const irr_operation_key_t &key,
        irr_time_us now_us, irr_operation_view_t &out, bool &duplicate);
    bool operationView(irr_operation_id_t id, irr_operation_view_t &out);
    irr_operation_store_status_t lookupOperation(irr_operation_id_t id, irr_operation_view_t &out);
    irr_operation_store_status_t operationHistory(uint16_t offset,
        const uint8_t *generation, irr_operation_page_t &out) const;
    /* Informational fault acknowledgements (WUI-24). These delegate to the
     * durable operation store and never touch run/safety/readiness state. When
     * the store is detached or not recovered they return its status unchanged. */
    irr_operation_store_status_t acknowledgeFault(uint8_t source, uint32_t serial,
        const char *code, size_t code_len, irr_time_us now_us);
    irr_operation_store_status_t listFaultAcks(irr_operation_fault_ack_t *out,
        size_t cap, size_t *out_count) const;
    irr_operation_store_status_t pruneFaultAcks(
        const irr_operation_fault_key_t *observed, size_t count);
    /* Operator-entered per-sensor soil calibration (WUI-13 first slice).
     * Validated numeric records only: this runtime does not qualify the sensor
     * as known/owned; that remains the API/commissioning owner's decision.
     * Identical values return the existing revision without a new append.
     * None of these wrappers change run/safety/control state. */
    irr_operation_store_status_t captureSoilCalibration(uint32_t sensor_serial,
        uint16_t dry_permille, uint16_t wet_permille, uint16_t gain_permille,
        int32_t offset_permille, irr_time_us now_us,
        irr_operation_calibration_t &out, bool &unchanged);
    /* Overload that discards the unchanged hint; DUPLICATE still reports an
     * identical record returned without a new append. */
    irr_operation_store_status_t captureSoilCalibration(uint32_t sensor_serial,
        uint16_t dry_permille, uint16_t wet_permille, uint16_t gain_permille,
        int32_t offset_permille, irr_time_us now_us,
        irr_operation_calibration_t &out);
    irr_operation_store_status_t listSoilCalibrations(
        irr_operation_calibration_t *out, size_t cap, size_t *out_count) const;
    bool getSoilCalibration(uint32_t sensor_serial,
        irr_operation_calibration_t &out) const;
    /* Bounded canonical timeline events (WUI-20 first slice). Pure listing and
     * transition emission delegate to the durable store; neither grants
     * authority or changes run/safety/readiness state. */
    irr_operation_store_status_t listFaultEvents(bool have_cursor,
        uint64_t cursor, size_t limit, irr_operation_store_event_t *out,
        size_t cap, size_t *out_count, uint64_t *out_next_cursor,
        size_t *out_retained, bool *out_truncated) const;
    irr_operation_store_status_t emitFaultEvents(
        const irr_operation_fault_key_t *observed, size_t count);
    /**
     * @brief True when the clock store is attached and ready.
     * @return true when the clock store is usable.
     */
    bool clockStoreReady() const { return clock_store_attached_ && clock_store_.ready; }
    /**
     * @brief Produce an owner-level clock snapshot.
     * @param now_us  Current monotonic instant.
     * @param out     Receives the snapshot.
     * @return        true when a snapshot was produced.
     */
    bool clockSnapshot(irr_time_us now_us, irr_clock_snapshot_t &out) const;
    /* Pure owner-thread diagnostics. No admission/policy dry-run is implied;
     * every mutation must independently recheck its own actual predicates. */
    bool readinessSnapshot(irr_time_us now_us, uint64_t zone_id,
                            irr_ccu_readiness_t &out) const;
    bool queueSnapshot(irr_time_us now_us, irr_ccu_queue_snapshot_t &out) const;
    irr_ccu_cancel_queued_result_t cancelQueuedOperation(const uint8_t authority[16],
        uint64_t id, irr_time_us now_us);

    /*
     * Attach the durable operation journal and reconcile interrupted work.
     * This restores readable facts, not authority. A fresh explicit run claim
     * and all other boot gates are also required for ordinary admission.
     * Recovered pre-dispatch admissions are cancelled; recovered post-dispatch
     * work is marked uncertain and all destinations remain inhibited. Known
     * retained bindings schedule STOP/CLOSE attempts, not new deliveries or
     * fabricated physical/resource reconciliation. Busy reconfiguration is
     * rejected without dropping the current journal or pending safety work.
     * Independently configured identity and a matching provisioned first record
     * are mandatory. Startup never initializes an empty journal automatically.
     * Idle re-verification of a prior claim revokes it, even for the same media
     * address: backing/context/geometry continuity cannot be inferred from it.
     */
    /**
     * @brief Attach the durable operation journal and reconcile interrupted work.
     *
     * Restores readable facts, not authority. Recovered pre-dispatch admissions
     * are cancelled; recovered post-dispatch work is marked uncertain and all
     * destinations remain inhibited. Startup never initializes an empty journal
     * automatically.
     *
     * @param media        Media object.
     * @param base_off     Region base offset.
     * @param region_size  Region size.
     * @param now_us       Current monotonic instant.
     * @return             true when the journal is recovered and ready.
     */
    bool configureOperationStore(irr_media_t *media, uint32_t base_off,
                                 uint32_t region_size, irr_time_us now_us);

    /* True only when a durable journal is attached and recovered. Readiness
     * and new admission fail closed while this is false. */
    /**
     * @brief True when a durable journal is attached and recovered.
     * @return true when the operation store is ready.
     */
    bool operationStoreReady() const { return operation_store_.ready; }
    /**
     * @brief True when recovery of interrupted work is still required.
     * @return true when recovery is required.
     */
    bool recoveryRequired() const {
        return irr_operation_store_recovery_required(&operation_store_) ||
            (budget_workspace_.live.configured && budget_workspace_.live.ledger.uncertain);
    }
    /* Pending safety attempts, not proof of physical recovery or a clear gate. */
    /**
     * @brief True while recovery has safety commands still to attempt.
     *
     * Pending attempts are not proof of physical recovery or a clear gate.
     *
     * @return true when recovery commands are pending.
     */
    bool recoveryCommandsPending() const;
    /* Owner-thread event port for qualified adapters. Recovery ignores the
     * identity-less live Feedback tuple and requires this target correlation.
     * An ACK only advances an attempt; it never clears uncertainty. */
    /**
     * @brief Owner-thread recovery status port.
     *
     * Recovery requires explicit target correlation; an ACK only advances an
     * attempt and never clears uncertainty.
     *
     * @param address       Source bus address.
     * @param message_type  Message type.
     * @param operation_id  Operation named by the message.
     * @param settled       Whether the target reported a settled outcome.
     * @param fault         Whether the target reported a fault.
     * @return              true when the message matched a recovery target.
     */
    bool noteRecoveryStatus(uint32_t address, uint8_t message_type,
                             irr_operation_id_t operation_id, bool settled, bool fault);
    /* Command context can be an old recovery operation, not the live queue. */
    /**
     * @brief Command context for the current tick.
     *
     * May be an old recovery operation rather than the live queue.
     *
     * @return Reference to the current delivery request.
     */
    const DeliveryRequest &commandRequest() const {
        return recovery_context_ ? recovery_order_ : wc_.current();
    }

    /*
     * Result of an operation-scoped stop request. The distinction matters:
     * acceptance of an asynchronous active stop is not a durable terminal,
     * while a queued cancellation is only reported after its CANCELLED
     * terminal record was committed. CcuRuntime always attaches its store, so
     * the queued result is durable here (unlike a direct no-store coordinator).
     */
    /**
     * @brief Result of an operation-scoped stop request.
     */
    enum class StopOperationResult : uint8_t {
        Rejected = 0,          /**< no live match or the cancellation was not durable */
        ActiveStopAccepted = 1,/**< bounded stop/isolation requested; terminal pending */
        QueuedCancelled = 2    /**< queued entry removed and CANCELLED committed */
    };

    /* Operation-scoped stop, delegated to the coordinator. A rejected queued
     * cancellation may have fenced admission; it never reports completion. */
    /**
     * @brief Stop the operation identified by @p id.
     * @param id      Operation identifier.
     * @param now_us  Current monotonic instant.
     * @return        Classified stop result.
     */
    StopOperationResult stopOperation(irr_operation_id_t id,
                                      irr_time_us now_us);

    /* Safety-wide STOP_ALL request. Queued cancellations are attempted through
     * the same durable path and the active operation enters the bounded abort
     * sequence. This call reports request dispatch only; the terminal result is
     * committed by later step() calls and is not implied here. */
    /**
     * @brief Request safety-wide STOP_ALL.
     *
     * Queued cancellations use the same durable path and the active operation
     * enters the bounded abort sequence. This reports request dispatch only;
     * terminals are committed by later step() calls.
     *
     * @param now_us  Current monotonic instant.
     */
    void abortAll(irr_time_us now_us);

    /* Advance the watering loop; returns the bus command to apply. */
    /**
     * @brief Advance the watering loop by one tick.
     * @param now_us       Current monotonic instant.
     * @param fb           Coordinator feedback.
     * @param moisture_fn  Soil sampling callback; may be null.
     * @param moisture_ctx Context passed to @p moisture_fn.
     * @return             Command to apply on the bus.
     */
    WcCommand step(irr_time_us now_us,
                   const WateringCoordinator::Feedback &fb,
                   MoistureSampleFn moisture_fn, void *moisture_ctx);

    /**
     * @brief Commissioning inventory coordinator.
     * @return Reference to the coordinator.
     */
    CommissioningCoordinator &commissioning() { return cc_; }
    /**
     * @brief Device supervisor.
     * @return Reference to the supervisor.
     */
    DeviceSupervisor &supervisor() { return sup_; }
    /**
     * @brief Delivery sequencer.
     * @return Reference to the sequencer.
     */
    WateringCoordinator &watering() { return wc_; }
    /**
     * @brief Watering loop.
     * @return Reference to the loop.
     */
    WateringLoop &loop() { return loop_; }
    /**
     * @brief Boot-integrity coordinator.
     * @return Reference to the coordinator.
     */
    BootIntegrityCoordinator &boot() { return boot_; }
    /**
     * @brief Durable operation journal.
     * @return Reference to the operation store.
     */
    const irr_operation_store_t &operationStore() const
    {
        return operation_store_;
    }

private:
    CleanRunResult cleanPredicates(irr_time_us now, bool opening,
                                  uint64_t &generation, uint8_t &basis);
    void freezeCleanRun();
    static bool validateConfiguration(void *ctx, const irr_config_zone_t *zone);
    static bool prepareConfiguration(void *ctx, const irr_config_zone_t *old_zone,
                                     const irr_config_zone_t *new_zone);
    bool projectConfiguration(const irr_config_zone_t &zone, uint64_t revision,
                              WateringEntry &entry) const;
    void finishConfiguration(irr_config_status_t status);
    /**
     * @brief Recovery sequencing phase for one retained target.
     */
    enum class RecoveryPhase : uint8_t {
        Stop,       /**< STOP not yet issued */
        WaitStop,   /**< waiting for PC terminal evidence */
        Close,      /**< CLOSE not yet issued */
        WaitClose,  /**< waiting for VC closed evidence */
        Attempted   /**< bounded attempt finished */
    };
    /**
     * @brief A retained target scheduled for recovery STOP/CLOSE attempts.
     */
    struct RecoveryTarget {
        irr_operation_id_t id = IRR_OPERATION_ID_NONE; /**< operation id */
        irr_zone_id_t zone_id = IRR_ZONE_ID_NONE;      /**< bound zone */
        irr_operation_binding_t binding{};             /**< retained binding */
        uint64_t requested_ul = 0;                     /**< original requested volume */
        irr_time_us deadline_us = IRR_TIME_NEVER;      /**< attempt deadline */
        RecoveryPhase phase = RecoveryPhase::Stop;     /**< current phase */
        bool acknowledged = false;                     /**< target acknowledged */
    };
    /**
     * @brief True when a recovery target's serial maps to a known address.
     * @param serial  Device serial.
     * @param role    Expected device role.
     * @return        true when the address is usable and unique.
     */
    bool recoveryAddressKnown(uint32_t serial, DeviceRole role) const;
    /**
     * @brief Publish recovery context for target @p index as the command context.
     * @param index  Recovery-target index.
     */
    void recoveryContext(uint32_t index);
    /**
     * @brief Advance recovery STOP/CLOSE attempts.
     * @param now_us  Current monotonic instant.
     * @return        Command to apply, or an empty command.
     */
    WcCommand stepRecovery(irr_time_us now_us);
    CommissioningCoordinator cc_; /**< commissioning inventory */
    DeviceSupervisor sup_;        /**< device supervisor */
    WateringCoordinator wc_;      /**< delivery sequencer */
    WateringLoop loop_;           /**< watering loop */
    BootIntegrityCoordinator boot_; /**< boot-integrity coordinator */
    irr_clock_authority_t clock_; /**< clock authority context */
    irr_clock_store_t clock_store_{}; /**< optional clock checkpoint store */
    bool clock_store_attached_ = false; /**< clock store attachment is sticky */
    irr_line_store_t line_store_{}; /**< optional per-PC line-enable store */
    bool line_store_attached_ = false; /**< line store attachment is sticky */
    irr_config_service_t config_service_{};
    irr_config_validate_fn config_validate_ = nullptr;
    void *config_validate_ctx_ = nullptr;
    irr_time_us config_now_us_ = 0;
    uint64_t config_effective_revision_ = 0;
    bool config_attached_ = false;
    bool config_effective_ = false;
    irr_operation_store_t operation_store_; /**< durable operation journal */
    irr_operation_budget_t budget_workspace_{}; /**< store-owned projection workspace */
    irr_operation_budget_profile_t budget_profile_{}; /**< qualified expected profile */
    bool budget_profile_configured_ = false;
    bool budget_profile_verified_ = false;
    bool budget_explicit_provision_ = false;
    bool common_meter_configured_ = false;
    bool common_meter_qualified_ = false;
    irr_operation_store_identity_t storage_identity_{}; /**< provisioned identity */
    bool storage_identity_configured_ = false; /**< identity publication flag */
    bool run_revoked_ = false; /**< run guard revoked */
    bool queue_time_domain_valid_ = true; /**< Reset cannot relabel live request times. */
    bool clean_frozen_ = false;
    bool clean_qualification_configured_ = false;
    uint8_t clean_qualification_digest_[32]{};
    RecoveryTarget recovery_targets_[IRR_OPERATION_STORE_SLOTS + IRR_BUDGET_SLOTS]{}; /**< recovery targets */
    uint32_t recovery_count_ = 0; /**< number of recovery targets */
    uint32_t recovery_context_index_ = 0; /**< active recovery context index */
    irr_time_us recovery_last_us_ = 0; /**< last recovery instant */
    DeliveryRequest recovery_order_{}; /**< recovery command context */
    bool recovery_context_ = false; /**< recovery context active */
};

} // namespace wc
} // namespace irr

extern "C" {
#endif /* __cplusplus */

/* C bridge for controllers/wc/ccu/main.c (single static instance). */
/** @brief Tick command: no command. */
#define IRR_CCU_WC_NONE 0
/** @brief Tick command: open the destination VC. */
#define IRR_CCU_WC_VCOPEN 1
/** @brief Tick command: close the destination VC. */
#define IRR_CCU_WC_VCCLOSE 2
/** @brief Tick command: renew the destination VC lease. */
#define IRR_CCU_WC_VCRENEW 3
/** @brief Tick command: start the PC. */
#define IRR_CCU_WC_PCSTART 4
/** @brief Tick command: stop the PC. */
#define IRR_CCU_WC_PCSTOP 5
/** @brief Tick command: renew the PC permit. */
#define IRR_CCU_WC_PCRENEW 6

/* Return codes for irr_ccu_runtime_stop_operation(). These mirror the
 * coordinator's distinction between an accepted asynchronous active stop and a
 * durably committed queued cancellation. */
/** @brief Stop result: no live match or the cancellation was not durable. */
#define IRR_CCU_STOP_REJECTED 0
/** @brief Stop result: active stop accepted; terminal still pending. */
#define IRR_CCU_STOP_ACTIVE_ACCEPTED 1
/** @brief Stop result: queued entry removed and CANCELLED committed. */
#define IRR_CCU_STOP_QUEUED_CANCELLED 2

/**
 * @brief Opaque runtime instance pointer.
 * @return Pointer to the single static runtime instance.
 */
void *irr_ccu_runtime_instance(void);
/**
 * @brief Record a boot-integrity check result.
 * @param id      Boot check id.
 * @param pass    Whether the check passed.
 * @param now_us  Current monotonic instant.
 */
void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us);
/**
 * @brief Finalize and report boot readiness.
 * @param now_us  Current monotonic instant.
 * @return        true when every blocking check passed.
 */
bool irr_ccu_runtime_boot_ready(uint64_t now_us);

/* Request an operation-scoped stop. Returns IRR_CCU_STOP_*; an active stop is
 * accepted asynchronously and a queued stop is only reported as cancelled
 * after its durable terminal was committed. A now_us outside the valid signed
 * monotonic domain returns IRR_CCU_STOP_REJECTED without changing queue state. */
/**
 * @brief Request an operation-scoped stop.
 *
 * An active stop is accepted asynchronously; a queued stop is reported as
 * cancelled only after its durable terminal was committed.
 *
 * @param operation_id  Operation identifier.
 * @param now_us        Current monotonic instant.
 * @return              One of @c IRR_CCU_STOP_*.
 */
int irr_ccu_runtime_stop_operation(uint64_t operation_id, uint64_t now_us);

/* Safety-wide STOP_ALL request. Dispatch only: later ticks commit terminals.
 * Invalid timestamps are clamped to the last valid instant so the abort and
 * durable queued cancellations still proceed. */
/**
 * @brief Request safety-wide STOP_ALL.
 *
 * Dispatch only: later ticks commit terminals. Invalid timestamps are clamped
 * to the last valid instant.
 *
 * @param now_us  Current monotonic instant.
 */
void irr_ccu_runtime_abort_all(uint64_t now_us);

/* Commissioning bridge: build the device inventory from bus discovery. `role`
 * is 0 = VC, 1 = PC. Returns 1 on success. */
/**
 * @brief Add a discovered device to the inventory.
 * @param serial   Device serial.
 * @param role     0 = VC, 1 = PC.
 * @param address  Bus address.
 * @return         1 on success, 0 otherwise.
 */
int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address);
/**
 * @brief Bind a device to a destination.
 * @param serial       Device serial.
 * @param destination  Destination index.
 * @return             1 on success, 0 otherwise.
 */
int irr_ccu_runtime_bind_destination(uint32_t serial, int destination);
/**
 * @brief Arm a commissioned device.
 * @param serial  Device serial.
 * @return        1 on success, 0 otherwise.
 */
int irr_ccu_runtime_arm(uint32_t serial);
/**
 * @brief Report link state for a device.
 * @param serial  Device serial.
 * @param up      Non-zero when the link is up.
 * @param now_us  Current monotonic instant.
 * @return        1 (the report is always accepted).
 */
int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us);

/* Look up a commissioned device's bus address (0 when unknown). */
/**
 * @brief Look up a commissioned device's bus address.
 * @param serial  Device serial.
 * @return        Bus address, or 0 when unknown.
 */
uint32_t irr_ccu_runtime_address(uint32_t serial);
/**
 * @brief Check whether a status message may be accepted.
 * @param address       Source bus address.
 * @param message_type  Message type.
 * @param operation_id  Operation named by the message.
 * @return              true when accepted.
 */
bool irr_ccu_runtime_accepts_status_from(uint32_t address, uint8_t message_type,
                                         uint64_t operation_id);

/**
 * @brief Configure clock authority limits and offset.
 * @param max_holdover_us  Maximum holdover duration.
 * @param max_error_us     Maximum accepted time error.
 * @param fixed_offset_min Fixed local UTC offset in minutes.
 * @return                 true when applied.
 */
bool irr_ccu_runtime_configure_clock(int64_t max_holdover_us, uint64_t max_error_us,
                                    int16_t fixed_offset_min);
/**
 * @brief Apply a UTC time sample.
 * @param source     Time source.
 * @param utc        UTC calendar sample.
 * @param now_us     Current monotonic instant.
 * @param error_us   Sample uncertainty.
 * @param drift_ppm  Estimated drift in ppm.
 * @return           true when applied.
 */
bool irr_ccu_runtime_sync_clock(int source, const irr_calendar_t *utc,
                                uint64_t now_us, uint64_t error_us, uint64_t drift_ppm);
/* Owner-thread ports; unknown reset reasons are reported as UNKNOWN. Neither
 * reset nor checkpoint recovery invents a fresh UTC sample or boot identity. */
/**
 * @brief Record a platform reset.
 *
 * Unknown reset reasons are reported as UNKNOWN. Neither reset nor checkpoint
 * recovery invents a fresh UTC sample or boot identity.
 *
 * @param boot_id  Boot identifier.
 * @param reason   Reset reason value.
 */
void irr_ccu_runtime_note_reset(uint32_t boot_id, int reason);
/**
 * @brief Produce an owner-level clock snapshot.
 * @param now_us  Current monotonic instant.
 * @param out     Receives the snapshot.
 * @return        true when produced.
 */
bool irr_ccu_runtime_clock_snapshot(uint64_t now_us, irr_clock_snapshot_t *out);
bool irr_ccu_runtime_readiness_snapshot(uint64_t now_us, uint64_t zone_id,
                                        irr_ccu_readiness_t *out);
bool irr_ccu_runtime_queue_snapshot(uint64_t now_us, irr_ccu_queue_snapshot_t *out);
irr_ccu_cancel_queued_result_t irr_ccu_runtime_cancel_queued(
    const uint8_t authority[16], uint64_t id, uint64_t now_us);
/**
 * @brief Attach the optional clock checkpoint region.
 * @param media        Media object.
 * @param base_off     Region base offset.
 * @param region_size  Region size.
 * @return             true when attached and recovered.
 */
bool irr_ccu_runtime_configure_clock_store(irr_media_t *media, uint32_t base_off,
                                           uint32_t region_size);
/**
 * @brief True when the clock store is attached and ready.
 * @return true when usable.
 */
bool irr_ccu_runtime_clock_store_ready(void);

/* Attach the durable operation journal. Returns false (and keeps runtime
 * dispatch disabled) when the store cannot recover. */
/**
 * @brief Attach the durable operation journal.
 * @param media        Media object.
 * @param base_off     Region base offset.
 * @param region_size  Region size.
 * @param now_us       Current monotonic instant.
 * @return             true when recovered; false keeps dispatch disabled.
 */
bool irr_ccu_runtime_configure_operation_store(irr_media_t *media,
                                               uint32_t base_off,
                                               uint32_t region_size,
                                               uint64_t now_us);
/**
 * @brief Publish the trusted storage identity.
 * @param identity  Identity bytes.
 * @param len       Byte count; must equal the required identity size.
 * @return          true when configured or already identical.
 */
bool irr_ccu_runtime_configure_storage_identity(const uint8_t *identity, size_t len);
/**
 * @brief Explicit first-run control enable intent.
 * @param now_us  Current monotonic instant.
 * @return        true when enabled or already running.
 */
bool irr_ccu_runtime_begin_control_run(uint64_t now_us);
/**
 * @brief True when control is suspended.
 * @return true when suspended.
 */
bool irr_ccu_runtime_control_suspended(void);

/* Current durable-store availability (false until a medium is attached and
 * recovered). Boot readiness includes this check. */
/**
 * @brief True when the durable operation store is available.
 * @return true when attached and recovered.
 */
bool irr_ccu_runtime_operation_store_ready(void);
/* Separate from readable storage: unresolved history or unavailable journal
 * requires recovery and prevents safe-to-actuate boot readiness. */
/**
 * @brief True when interrupted work requires recovery.
 * @return true when recovery is required.
 */
bool irr_ccu_runtime_recovery_required(void);
/**
 * @brief Report a recovery-target status.
 * @param address       Source bus address.
 * @param message_type  Message type.
 * @param operation_id  Operation named by the message.
 * @param settled       Whether the target settled.
 * @param fault         Whether the target faulted.
 * @return              true when matched to a recovery target.
 */
bool irr_ccu_runtime_note_recovery_status(uint32_t address, uint8_t message_type,
                                          uint64_t operation_id, bool settled, bool fault);

/**
 * @brief PC command context, including identified recovery STOP (zero permit).
 */
typedef struct {
    uint8_t valve_index;   /**< 0..3 outlet */
    uint64_t volume_ul;    /**< requested volume in microlitres */
    uint64_t operation_id; /**< durable identity; zero is no active command context */
    int64_t deadline_us;   /**< absolute completion deadline (CCU local time) */
    int64_t permit_us;     /**< absolute permit expiry (CCU local time; the wire
                            *   carries only a relative duration) */
    uint32_t renewal_seq;  /**< PC_RENEW transaction sequence */
} irr_ccu_order_t;

/* Advance one tick; returns IRR_CCU_WC_* and fills *serial / *lease_us (and
 * *order for PC commands; may be NULL). */
/**
 * @brief Advance the runtime by one tick.
 * @param now_us            Current monotonic instant.
 * @param vc_open_ack       VC reported open.
 * @param vc_closed_ack     VC reported closed.
 * @param pc_terminal       PC reached a terminal state.
 * @param pc_fault          PC reported a latched fault.
 * @param pc_dose_complete  PC reported the dose complete.
 * @param pc_dose_ul        PC measured dose.
 * @param pc_dose_validity  Validity of @p pc_dose_ul.
 * @param serial            Receives the target serial, or NULL.
 * @param lease_us          Receives the lease duration, or NULL.
 * @param order             Receives PC command context, or NULL.
 * @return                  One of @c IRR_CCU_WC_*.
 */
int irr_ccu_runtime_tick(uint64_t now_us,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_fault,
                         bool pc_dose_complete,
                         uint64_t pc_dose_ul, uint8_t pc_dose_validity,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order);

#ifdef __cplusplus
}
#endif

#endif /* IRR_CONTROLLERS_WC_CCU_CCU_RUNTIME_H */
