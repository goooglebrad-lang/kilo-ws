#ifndef IRR_SHARED_DATA_OPERATION_STORE_H
#define IRR_SHARED_DATA_OPERATION_STORE_H

/*
 * Bounded durable operation admission store (GP-18 primitive).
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

/* Eight total slots: at most four active operations plus recent results. */
#define IRR_OPERATION_STORE_SLOTS 8u
#define IRR_OPERATION_STORE_ACTIVE_CAPACITY IRR_OPERATION_QUEUE_CAPACITY

/* Admission/dispatch schema; terminal records have a per-kind version below. */
#define IRR_OPERATION_STORE_SCHEMA_VERSION 2u
/* Per-kind version: v3 terminals persist whether this was an unclean-recovery
 * result. V1/v2 terminal history remains readable, without invented proof. */
#define IRR_OPERATION_STORE_TERMINAL_VERSION 3u
#define IRR_OPERATION_STORE_IDENTITY_BYTES 16u

typedef struct {
    uint8_t bytes[IRR_OPERATION_STORE_IDENTITY_BYTES];
} irr_operation_store_identity_t;

bool irr_operation_store_identity_valid(const irr_operation_store_identity_t *identity);

/* Owner-resolved immutable physical targets. These are serial identities, not
 * transient bus addresses; recovery must not infer them from current topology.
 * Requesters still submit only zone IDs through irr_operation_request_t. */
typedef struct {
    uint32_t pc_serial;
    uint32_t vc_serial; /* zero only for a VC-less PC line */
    uint8_t physical_outlet;
} irr_operation_binding_t;

typedef struct {
    irr_operation_request_t request;
    irr_operation_binding_t binding;
    /* Evidence supplied by the admission owner, NOT a reservation performed by
     * this store. Zero means no budget barrier was supplied. Never substitute
     * requested volume for it. A positive reservation must cover the request.
     * Full shared-ledger integration remains a separate acceptance gate. */
    uint64_t reserved_ul;
} irr_operation_admission_t;

typedef enum {
    IRR_OPERATION_STORE_OK = 0,
    IRR_OPERATION_STORE_ERR_ARGUMENT = -1,
    IRR_OPERATION_STORE_ERR_NOT_RECOVERED = -2,
    IRR_OPERATION_STORE_ERR_STORAGE = -3,
    IRR_OPERATION_STORE_ERR_CORRUPT = -4,
    IRR_OPERATION_STORE_ERR_FULL = -5,
    IRR_OPERATION_STORE_ERR_NOT_FOUND = -6,
    IRR_OPERATION_STORE_ERR_STATE = -7,
    IRR_OPERATION_STORE_ERR_EXPIRED = -8,
    IRR_OPERATION_STORE_ERR_WINDOW = -9,
    IRR_OPERATION_STORE_ERR_EXHAUSTED = -10,
    IRR_OPERATION_STORE_ERR_IDENTITY = -11,
    IRR_OPERATION_STORE_ERR_SUSPENDED = -12
} irr_operation_store_status_t;

typedef enum {
    IRR_OPERATION_STORE_RECOVERY_NONE = 0,
    IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH = 1,
    IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH = 2
} irr_operation_store_recovery_t;

/* Terminal result submitted once by the executor. */
typedef struct {
    irr_operation_id_t id;
    irr_operation_outcome_t outcome;
    irr_operation_rejection_t rejection;
    uint8_t isolation_quality;
    uint64_t common_meter_ul;
    uint64_t estimated_destination_ul;
    uint64_t uncertain_ul;
    irr_time_us finished_us;
} irr_operation_result_t;

typedef struct {
    irr_operation_request_t request;
    irr_operation_binding_t binding;
    irr_operation_view_t view;
    irr_time_us dispatch_intent_us;
    bool dispatch_intent;
    bool terminal_committed;
    bool recovery_required; /* this terminal retains unresolved safety evidence */
    bool binding_known; /* false only for recovered v1 admissions */
    irr_operation_store_recovery_t recovery;
} irr_operation_store_entry_t;

typedef struct {
    irr_journal_t journal;
    uint32_t active_count;
    irr_operation_id_t next_id;
    bool ready;
    /* Projection of unresolved terminal evidence across the entire retained
     * journal, not only the recent result slots. No unaudited clear exists. */
    bool recovery_latched;
    bool identity_required;
    bool identity_seen;
    irr_operation_store_identity_t expected_identity;
    bool run_guard_required;
    bool run_guard_owned; /* volatile current-owner claim, never restored by replay */
    bool run_guard_revoked; /* sticky across recover(), cleared only by a new context */
    uint64_t run_guard_id;
    irr_operation_store_status_t status;
    irr_operation_store_entry_t entries[IRR_OPERATION_STORE_SLOTS];
} irr_operation_store_t;

void irr_operation_store_init(irr_operation_store_t *store, irr_media_t *media,
                               uint32_t base_off, uint32_t region_size);

/* Enable before recovery, using an identity from trusted durable provisioning
 * OUTSIDE this replaceable journal. Missing/mismatched identity fails closed.
 * Bare init is for diagnostic/codec use, not production control ownership. */
bool irr_operation_store_require_identity(irr_operation_store_t *store,
    const irr_operation_store_identity_t *expected);

/* Enable before recovery. A recovered guard is not a current-owner claim.
 * Diagnostic bare mode remains available outside product control ownership. */
bool irr_operation_store_require_run_guard(irr_operation_store_t *store);
bool irr_operation_store_control_suspended(const irr_operation_store_t *store);

/* Explicit first-run claim on a matching identity-only journal. Publishes an
 * owner token only after sync/readback. No cold adoption, resume or clean-close
 * exists until a complete durable state checkpoint can justify it. */
irr_operation_store_status_t irr_operation_store_open_run_guard(
    irr_operation_store_t *store, irr_time_us now_us, uint64_t *out_run_id);

/* Immediate RAM revocation needs no I/O: an existing durable open guard makes
 * any subsequent cold owner suspended, even if later abort writes fail. */
void irr_operation_store_suspend_run(irr_operation_store_t *store);

/* Explicit provisioning ONLY of an entirely erased, never-used/quiescent region.
 * Does not erase existing evidence, migrate, or clear physical uncertainty. The
 * generic journal append may prepare bytes in the already-verified blank range.
 * The caller must first durably provision a fresh unique identity independently;
 * never call this automatically after startup sees an empty/lost journal.
 * Static identity does not prove non-rollback; monotonic guards remain required. */
irr_operation_store_status_t irr_operation_store_provision_empty(
    irr_media_t *media, uint32_t base_off, uint32_t region_size,
    const irr_operation_store_identity_t *identity);

/*
 * Recover the journal and rebuild the bounded entry table. Returns the number
 * of active operations; check store->ready/store->status as well (zero can
 * mean empty or failed recovery). Recovery does not write reconciliation
 * records; the caller must finish recovered work through the store.
 */
uint32_t irr_operation_store_recover(irr_operation_store_t *store);

/* Durably admit the complete owner-resolved envelope. Window/expiry are checked
 * against now_us. Legacy v1 records are recoverable without invented binding or
 * reservation evidence; only v2 envelopes can be newly admitted. */
irr_operation_store_status_t irr_operation_store_admit(
    irr_operation_store_t *store, const irr_operation_admission_t *admission,
    irr_time_us now_us, irr_operation_id_t *out_id,
    irr_operation_view_t *out_view);

/*
 * Durably record that the executor may be about to issue an irreversible
 * command. Repeated intent for the same active operation is idempotent.
 */
irr_operation_store_status_t irr_operation_store_dispatch_intent(
    irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_phase_t phase, irr_time_us now_us,
    irr_operation_view_t *out_view);

/*
 * Durably commit one terminal result. Success and uncertain outcomes require a
 * prior DISPATCH_INTENT. A terminal operation cannot be finished twice.
 */
irr_operation_store_status_t irr_operation_store_finish(
    irr_operation_store_t *store, const irr_operation_result_t *result,
    irr_operation_view_t *out_view);

/* Copy the retained entry for an operation. Terminal entries may be evicted. */
bool irr_operation_store_get(const irr_operation_store_t *store,
                             irr_operation_id_t id,
                             irr_operation_store_entry_t *out_entry);

uint32_t irr_operation_store_active_count(const irr_operation_store_t *store);

/*
 * Number of recovered operations that may already have actuated and still have
 * no terminal record. A non-zero count blocks admission. Zero is NOT proof of
 * recovery: terminal history can still hold the persistent latch. Use
 * recovery_required for actuation gates.
 * SUCCESS is forbidden here; CANCELLED/FAILED/UNCERTAIN preserve the unclean
 * marker and cannot substitute for a future audited recovery-clear protocol.
 */
uint32_t irr_operation_store_unreconciled_count(
    const irr_operation_store_t *store);

/* Fail-closed actuation gate: true for unreadable/unrecovered storage, active
 * recovered dispatches, or latched unknown water/physical state. A readable
 * store can still finish safety results and serve history while this is true.
 * Result eviction, acknowledge, reboot and terminal reconciliation cannot
 * clear the latch. A future durable audited recovery protocol must do so;
 * The guarantee requires retained journal evidence. Detecting lost/erased or
 * substituted storage needs an independent provisioned anchor/boot guard; this
 * bare diagnostic mode cannot distinguish those bytes from fresh empty storage.
 * Required mode rejects missing/mismatched markers against an independently
 * supplied identity. The real authority loader and same-identity rollback guard
 * remain owner responsibilities. Never erase/reformat as recovery-clear. */
bool irr_operation_store_recovery_required(const irr_operation_store_t *store);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_OPERATION_STORE_H */
