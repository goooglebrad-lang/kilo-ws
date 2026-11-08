#ifndef IRR_SHARED_DATA_OPERATION_STORE_H
#define IRR_SHARED_DATA_OPERATION_STORE_H

/**
 * @file operation_store.h
 * @brief Bounded durable operation admission store (GP-18 primitive).
 *
 * @req FLS-T-010
 *
 * This store owns one journal region and records only the durable operation
 * facts needed to gate dispatch and classify an unclean restart:
 *
 *   IDENTITY         provisioned identifier (first record in required mode)
 *   BOOT_RUN_GUARD   potential authority run; replay never restores ownership
 *   ADMIT            operation ID, request, immutable binding, reservation evidence,
 *                    accepted monotonic time (one atomic journal record)
 *   DISPATCH_INTENT  operation ID, intended phase, intent time
 *   TERMINAL         operation ID, outcome, measured/estimated/uncertain volume
 *
 * An operation ID is published only after its ADMIT record has been written,
 * synced and read back by the journal. IDs are derived from the highest
 * recovered ADMIT, so they are never reused while the journal is intact.
 * DISPATCH_INTENT is a separate durable barrier; it must succeed before the
 * executor issues the first irreversible hydraulic command. A terminal record
 * is the only durable evidence that the operation is finished.
 *
 * Recovery is classification, not a new admission: an ADMIT without a
 * DISPATCH_INTENT is safe to cancel, while a DISPATCH_INTENT without a TERMINAL
 * may have actuated and is reported as uncertain. Recovered active work cannot
 * be dispatched again through this store; the owner must finish/reconcile it.
 *
 * Deliberately out of scope here (still owned by the caller/GP-18 integration):
 * readiness, revision authority, budget admission/settlement, scope conflicts, FIFO
 * scheduling, client idempotency keys, clean checkpoints/audited re-enable,
 * bus STOP/CLOSE recovery,
 * queued-work revalidation at dispatch and journal compaction. The journal
 * region is fixed and linear, so a full
 * journal rejects admission until a future checkpoint/generation step exists.
 * Terminal results are retained on a best-effort bounded basis and may be
 * evicted by newer admissions; active operations are never evicted.
 *
 * One owner must serialize all access to one store and its journal region.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/journal.h"
#include "shared/control/operation.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Total entry slots: at most four active operations plus recent results. */
#define IRR_OPERATION_STORE_SLOTS 8u
/** @brief Maximum active operations. */
#define IRR_OPERATION_STORE_ACTIVE_CAPACITY IRR_OPERATION_QUEUE_CAPACITY

/** @brief Admission/dispatch schema version. */
#define IRR_OPERATION_STORE_SCHEMA_VERSION 2u
/**
 * @brief Per-kind terminal record version.
 *
 * v3 terminals persist whether this was an unclean-recovery result. V1/v2
 * terminal history remains readable, without invented proof.
 */
#define IRR_OPERATION_STORE_TERMINAL_VERSION 3u
/** @brief Provisioned identity size in bytes. */
#define IRR_OPERATION_STORE_IDENTITY_BYTES 16u

/** @brief Provisioned store identity. */
typedef struct {
    uint8_t bytes[IRR_OPERATION_STORE_IDENTITY_BYTES]; /**< Opaque identity bytes. */
} irr_operation_store_identity_t;

/**
 * @brief Validate a provisioned store identity.
 * @param identity  Identity.
 * @return          true when the identity is usable (not all zero).
 */
bool irr_operation_store_identity_valid(const irr_operation_store_identity_t *identity);

/**
 * @brief Owner-resolved immutable physical targets.
 *
 * These are serial identities, not transient bus addresses; recovery must not
 * infer them from current topology. Requesters still submit only zone IDs
 * through irr_operation_request_t.
 */
typedef struct {
    uint32_t pc_serial;      /**< Owning PC serial. */
    uint32_t vc_serial;      /**< Owning VC serial; zero only for a VC-less PC line. */
    uint8_t physical_outlet; /**< PC outlet. */
} irr_operation_binding_t;

/** @brief Complete owner-resolved admission envelope. */
typedef struct {
    irr_operation_request_t request;  /**< Admission request. */
    irr_operation_binding_t binding;  /**< Immutable physical binding. */
    /**
     * @brief Evidence supplied by the admission owner.
     *
     * Not a reservation performed by this store. Zero means no budget barrier
     * was supplied. Never substitute requested volume for it. A positive
     * reservation must cover the request. Full shared-ledger integration
     * remains a separate acceptance gate.
     */
    uint64_t reserved_ul;
} irr_operation_admission_t;

/** @brief Operation-store result codes. */
typedef enum {
    IRR_OPERATION_STORE_OK = 0,               /**< Success. */
    IRR_OPERATION_STORE_ERR_ARGUMENT = -1,    /**< Invalid argument. */
    IRR_OPERATION_STORE_ERR_NOT_RECOVERED = -2, /**< Recovery not completed. */
    IRR_OPERATION_STORE_ERR_STORAGE = -3,     /**< Durable write failed. */
    IRR_OPERATION_STORE_ERR_CORRUPT = -4,     /**< Journal evidence corrupt. */
    IRR_OPERATION_STORE_ERR_FULL = -5,        /**< Store/journal full. */
    IRR_OPERATION_STORE_ERR_NOT_FOUND = -6,   /**< Operation not retained. */
    IRR_OPERATION_STORE_ERR_STATE = -7,       /**< Invalid state transition. */
    IRR_OPERATION_STORE_ERR_EXPIRED = -8,     /**< Request expired. */
    IRR_OPERATION_STORE_ERR_WINDOW = -9,      /**< Outside the request window. */
    IRR_OPERATION_STORE_ERR_EXHAUSTED = -10,  /**< ID/sequence exhausted. */
    IRR_OPERATION_STORE_ERR_IDENTITY = -11,   /**< Identity missing/mismatched. */
    IRR_OPERATION_STORE_ERR_SUSPENDED = -12   /**< Control ownership suspended. */
} irr_operation_store_status_t;

/** @brief Classification of recovered active work. */
typedef enum {
    IRR_OPERATION_STORE_RECOVERY_NONE = 0,                      /**< No recovery. */
    IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH = 1, /**< Safe to cancel. */
    IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH = 2   /**< May have actuated. */
} irr_operation_store_recovery_t;

/** @brief Terminal result submitted once by the executor. */
typedef struct {
    irr_operation_id_t id;                /**< Operation ID. */
    irr_operation_outcome_t outcome;      /**< Final outcome. */
    irr_operation_rejection_t rejection;  /**< Rejection reason, if any. */
    uint8_t isolation_quality;            /**< Isolation evidence quality. */
    uint64_t common_meter_ul;             /**< Measured common-meter volume. */
    uint64_t estimated_destination_ul;    /**< Estimated destination volume. */
    uint64_t uncertain_ul;                /**< Bounded uncertainty. */
    irr_time_us finished_us;              /**< Terminal instant. */
} irr_operation_result_t;

/** @brief One retained operation entry. */
typedef struct {
    irr_operation_request_t request;   /**< Admission request. */
    irr_operation_binding_t binding;   /**< Physical binding. */
    irr_operation_view_t view;         /**< Observed view. */
    irr_time_us dispatch_intent_us;    /**< Dispatch-intent instant. */
    bool dispatch_intent;              /**< Dispatch intent recorded. */
    bool terminal_committed;           /**< Terminal result recorded. */
    bool recovery_required;            /**< Unresolved safety evidence retained. */
    bool binding_known;                /**< false only for recovered v1 admissions. */
    irr_operation_store_recovery_t recovery; /**< Recovery classification. */
} irr_operation_store_entry_t;

/** @brief Durable operation store state. */
typedef struct {
    irr_journal_t journal;   /**< Backing journal. */
    uint32_t active_count;   /**< Active operations. */
    irr_operation_id_t next_id; /**< Next operation ID to allocate. */
    bool ready;              /**< Recovery completed. */
    /**
     * @brief Projection of unresolved terminal evidence across the entire
     *        retained journal, not only the recent result slots.
     */
    bool recovery_latched;
    bool identity_required;  /**< Provisioned identity must match. */
    bool identity_seen;      /**< Identity record was recovered. */
    irr_operation_store_identity_t expected_identity; /**< Required identity. */
    bool run_guard_required; /**< Boot-run guard is required. */
    bool run_guard_owned;    /**< Volatile current-owner claim; never replayed. */
    bool run_guard_revoked;  /**< Sticky across recover(); cleared by a new context. */
    uint64_t run_guard_id;   /**< Current boot-run token. */
    irr_operation_store_status_t status; /**< Last status. */
    irr_operation_store_entry_t entries[IRR_OPERATION_STORE_SLOTS]; /**< Entries. */
} irr_operation_store_t;

/**
 * @brief Bind an operation store to a journal region.
 * @param store        Store.
 * @param media        Backing media.
 * @param base_off     Region start offset.
 * @param region_size  Region size in bytes.
 */
void irr_operation_store_init(irr_operation_store_t *store, irr_media_t *media,
                               uint32_t base_off, uint32_t region_size);

/**
 * @brief Require a provisioned identity before recovery.
 *
 * The identity must come from trusted durable provisioning OUTSIDE this
 * replaceable journal. Missing/mismatched identity fails closed. Bare init is
 * for diagnostic/codec use, not production control ownership.
 *
 * @param store     Store.
 * @param expected  Required identity.
 * @return          true when the requirement was installed.
 */
bool irr_operation_store_require_identity(irr_operation_store_t *store,
    const irr_operation_store_identity_t *expected);

/**
 * @brief Require the boot-run guard before recovery.
 *
 * A recovered guard is not a current-owner claim. Diagnostic bare mode remains
 * available outside product control ownership.
 *
 * @param store  Store.
 * @return       true when the requirement was installed.
 */
bool irr_operation_store_require_run_guard(irr_operation_store_t *store);

/**
 * @brief Test whether control ownership is suspended.
 * @param store  Store.
 * @return       true when control is suspended.
 */
bool irr_operation_store_control_suspended(const irr_operation_store_t *store);

/**
 * @brief Make an explicit first-run claim on a matching identity-only journal.
 *
 * Publishes an owner token only after sync/readback. No cold adoption, resume
 * or clean-close exists until a complete durable state checkpoint can justify
 * it.
 *
 * @param store       Store.
 * @param now_us      Current monotonic instant.
 * @param out_run_id  Receives the boot-run token.
 * @return            Status code.
 */
irr_operation_store_status_t irr_operation_store_open_run_guard(
    irr_operation_store_t *store, irr_time_us now_us, uint64_t *out_run_id);

/**
 * @brief Immediately revoke the current owner claim in RAM.
 *
 * Needs no I/O: an existing durable open guard makes any subsequent cold owner
 * suspended, even if later abort writes fail.
 *
 * @param store  Store.
 */
void irr_operation_store_suspend_run(irr_operation_store_t *store);

/**
 * @brief Provision an identity into a blank, never-used journal region.
 *
 * Does not erase existing evidence, migrate, or clear physical uncertainty. The
 * generic journal append may prepare bytes in the already-verified blank range.
 * The caller must first durably provision a fresh unique identity
 * independently; never call this automatically after startup sees an
 * empty/lost journal. Static identity does not prove non-rollback; monotonic
 * guards remain required.
 *
 * @param media        Backing media.
 * @param base_off     Region start offset.
 * @param region_size  Region size in bytes.
 * @param identity     Identity to provision.
 * @return             Status code.
 */
irr_operation_store_status_t irr_operation_store_provision_empty(
    irr_media_t *media, uint32_t base_off, uint32_t region_size,
    const irr_operation_store_identity_t *identity);

/**
 * @brief Recover the journal and rebuild the bounded entry table.
 *
 * Returns the number of active operations; check
 * @c store->ready / @c store->status as well (zero can mean empty or failed
 * recovery). Recovery does not write reconciliation records; the caller must
 * finish recovered work through the store.
 *
 * @param store  Store.
 * @return       Active operation count.
 */
uint32_t irr_operation_store_recover(irr_operation_store_t *store);

/**
 * @brief Durably admit the complete owner-resolved envelope.
 *
 * Window/expiry are checked against @p now_us. Legacy v1 records are
 * recoverable without invented binding or reservation evidence; only v2
 * envelopes can be newly admitted.
 *
 * @param store      Store.
 * @param admission  Admission envelope.
 * @param now_us     Current monotonic instant.
 * @param out_id     Receives the allocated operation ID.
 * @param out_view   Receives the initial view.
 * @return           Status code.
 */
irr_operation_store_status_t irr_operation_store_admit(
    irr_operation_store_t *store, const irr_operation_admission_t *admission,
    irr_time_us now_us, irr_operation_id_t *out_id,
    irr_operation_view_t *out_view);

/**
 * @brief Durably record that the executor may issue an irreversible command.
 *
 * Repeated intent for the same active operation is idempotent.
 *
 * @param store     Store.
 * @param id        Operation ID.
 * @param phase     Intended phase.
 * @param now_us    Current monotonic instant.
 * @param out_view  Receives the updated view.
 * @return          Status code.
 */
irr_operation_store_status_t irr_operation_store_dispatch_intent(
    irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_phase_t phase, irr_time_us now_us,
    irr_operation_view_t *out_view);

/**
 * @brief Durably commit one terminal result.
 *
 * Success and uncertain outcomes require a prior DISPATCH_INTENT. A terminal
 * operation cannot be finished twice.
 *
 * @param store     Store.
 * @param result    Terminal result.
 * @param out_view  Receives the terminal view.
 * @return          Status code.
 */
irr_operation_store_status_t irr_operation_store_finish(
    irr_operation_store_t *store, const irr_operation_result_t *result,
    irr_operation_view_t *out_view);

/**
 * @brief Copy the retained entry for an operation.
 *
 * Terminal entries may be evicted.
 *
 * @param store      Store.
 * @param id         Operation ID.
 * @param out_entry  Receives the entry.
 * @return           true when the entry is retained.
 */
bool irr_operation_store_get(const irr_operation_store_t *store,
                             irr_operation_id_t id,
                             irr_operation_store_entry_t *out_entry);

/**
 * @brief Number of active operations.
 * @param store  Store.
 * @return       Active operation count.
 */
uint32_t irr_operation_store_active_count(const irr_operation_store_t *store);

/**
 * @brief Number of recovered operations that may have actuated without a
 *        terminal record.
 *
 * A non-zero count blocks admission. Zero is NOT proof of recovery: terminal
 * history can still hold the persistent latch. Use @ref
 * irr_operation_store_recovery_required for actuation gates. SUCCESS is
 * forbidden here; CANCELLED/FAILED/UNCERTAIN preserve the unclean marker and
 * cannot substitute for a future audited recovery-clear protocol.
 *
 * @param store  Store.
 * @return       Unreconciled operation count.
 */
uint32_t irr_operation_store_unreconciled_count(
    const irr_operation_store_t *store);

/**
 * @brief Fail-closed actuation gate.
 *
 * True for unreadable/unrecovered storage, active recovered dispatches, or
 * latched unknown water/physical state. A readable store can still finish
 * safety results and serve history while this is true. Result eviction,
 * acknowledge, reboot and terminal reconciliation cannot clear the latch; a
 * future durable audited recovery protocol must do so. The guarantee requires
 * retained journal evidence. Detecting lost/erased or substituted storage needs
 * an independent provisioned anchor/boot guard; this bare diagnostic mode
 * cannot distinguish those bytes from fresh empty storage. Required mode
 * rejects missing/mismatched markers against an independently supplied
 * identity. The real authority loader and same-identity rollback guard remain
 * owner responsibilities. Never erase/reformat as recovery-clear.
 *
 * @param store  Store.
 * @return       true when actuation must be refused.
 */
bool irr_operation_store_recovery_required(const irr_operation_store_t *store);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_OPERATION_STORE_H */
