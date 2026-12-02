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
 * readiness, revision authority, scope conflicts, FIFO
 * scheduling, clean checkpoints/audited re-enable,
 * bus STOP/CLOSE recovery,
 * queued-work revalidation at dispatch and journal compaction. The journal
 * region is fixed and linear, so a full
 * journal rejects admission until a future checkpoint/generation step exists.
 * Terminal results may leave the bounded RAM cache but keyed outcomes remain
 * searchable in the retained linear journal. Active operations are never evicted.
 * No compaction/erase is authorized; full storage refuses new admission.
 *
 * One owner must serialize all access to one store and its journal region.
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared/control/journal.h"
#include "shared/control/operation.h"
#include "shared/control/budget.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Total entry slots: at most four active operations plus recent results. */
#define IRR_OPERATION_STORE_SLOTS 8u
/** @brief Maximum active operations. */
#define IRR_OPERATION_STORE_ACTIVE_CAPACITY IRR_OPERATION_QUEUE_CAPACITY

/** @brief Admission/dispatch schema version. */
#define IRR_OPERATION_STORE_SCHEMA_VERSION 2u
/** @brief Keyed ADMIT v4: tag 0, v2 fields 1..94, key 95..110, flags 111 (bit 0 derived window). */
#define IRR_OPERATION_STORE_ADMIT_VERSION 4u
/** @brief Atomic budget admission: v4 fields plus profile ID and accounting class. */
#define IRR_OPERATION_STORE_BUDGET_ADMIT_VERSION 5u

#define IRR_OPERATION_BUDGET_MAX_ZONES 36u
#define IRR_OPERATION_BUDGET_WORKSPACE_MAX_BYTES 4608u
#define IRR_OPERATION_BUDGET_ACCOUNT_IRRIGATION 0u
typedef struct {
    irr_zone_id_t zone_id;
    uint64_t rolling_cap_ul;
    irr_time_us minimum_interval_us;
} irr_operation_budget_zone_t;

typedef struct {
    uint64_t id;
    uint64_t capacity_ul;
    uint64_t reserve_ul;
    uint8_t count;
    irr_operation_budget_zone_t zones[IRR_OPERATION_BUDGET_MAX_ZONES];
} irr_operation_budget_profile_t;

/** @brief Typed single-journal budget projection; never serialize raw structs. */
typedef struct {
    irr_operation_budget_profile_t profile;
    irr_budget_t ledger;
    bool configured;
    bool inventory_seen;
    bool batch_open;
    bool legacy_seen;
    bool rebase_required;
    uint8_t batch_received;
} irr_operation_budget_projection_t;

/**
 * @brief Explicit bounded caller-owned workspace, retained for store lifetime.
 * No allocation and no budget-sized automatic replay/candidate copies. The
 * replay projection is scratch, not a second authority/cache/writer. Access is
 * serialized with the store; callers must not mutate it while attached.
 */
typedef struct {
    irr_operation_budget_projection_t live;
    irr_operation_budget_projection_t replay;
    irr_budget_t candidate;
} irr_operation_budget_t;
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
     * Budget-authoritative admission overrides this with its actual reservation
     * in the same ADMIT v5. Older diagnostic records retain this field as caller
     * evidence only, never as proof of a shared-ledger reservation.
     */
    uint64_t reserved_ul;
    uint64_t budget_profile_id; /**< Store-selected committed profile; zero for legacy. */
    uint8_t accounting_class; /**< 0 irrigation; unsupported draw classes refused. */
} irr_operation_admission_t;

/** @brief Operation-store result codes. */
typedef enum {
    IRR_OPERATION_STORE_OK = 0,               /**< Success. */
    IRR_OPERATION_STORE_DUPLICATE = 1,        /**< Original returned; MUST NOT dispatch/charge. */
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
    IRR_OPERATION_STORE_ERR_SUSPENDED = -12,  /**< Control ownership suspended. */
    IRR_OPERATION_STORE_ERR_CONFLICT = -13,  /**< Key already used for different intent. */
    IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED = -14, /**< No key in complete retained journal. */
    IRR_OPERATION_STORE_ERR_BUDGET_PROFILE = -15,
    IRR_OPERATION_STORE_ERR_BUDGET_UNKNOWN = -16,
    IRR_OPERATION_STORE_ERR_BUDGET_WATER = -17,
    IRR_OPERATION_STORE_ERR_BUDGET_CAP = -18,
    IRR_OPERATION_STORE_ERR_BUDGET_INTERVAL = -19,
    IRR_OPERATION_STORE_ERR_BUDGET_REBASE = -20,
    IRR_OPERATION_STORE_ERR_QUEUE_FULL = -21 /**< Waiting/admitted work capacity, not media exhaustion. */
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
    bool meter_qualified;                 /**< Explicit common-meter qualification, not inferred. */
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
    uint64_t budget_profile_id;        /**< Atomic budget admission evidence, else zero. */
    irr_operation_store_recovery_t recovery; /**< Recovery classification. */
} irr_operation_store_entry_t;

/**
 * @brief Owner policy codec. apply=false must validate without side effects;
 * apply=true explicitly restores policy evidence during visit_policy only.
 * Must not reenter the store, write media, or claim a clean checkpoint.
 */
typedef bool (*irr_operation_store_policy_fn)(void *ctx, const uint8_t *payload,
                                            uint8_t len, bool apply);

#define IRR_OPERATION_STORE_DIGEST_BYTES 32u
#define IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW 1u
#define IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP 2u
#define IRR_OPERATION_STORE_RECOVER_VERSION 1u

/** Caller-qualified evidence, not authentication or physical proof by the store. */
typedef struct {
    bool desired_enable_on_restart;
    uint8_t quiescence_basis;
    uint64_t run_token;
    uint64_t operation_id_highwater;
    uint64_t config_revision;
    uint64_t budget_profile_id;
    irr_time_us now_us;
    uint64_t quiescence_generation;
    uint8_t config_digest[IRR_OPERATION_STORE_DIGEST_BYTES];
    uint8_t policy_digest[IRR_OPERATION_STORE_DIGEST_BYTES];
    uint32_t policy_count;
} irr_operation_store_close_t;

typedef struct {
    bool explicit_enable_intent;
    uint64_t config_revision;
    uint64_t budget_profile_id;
    irr_time_us now_us;
    uint8_t config_digest[IRR_OPERATION_STORE_DIGEST_BYTES];
} irr_operation_store_open_t;

/** Read-only replay summary. CLOSED is eligibility, never live authority. */
typedef struct {
    bool closed;
    bool recovered; /**< Latest checkpoint is audited RECOVER, not CLEAN_CLOSE. */
    bool revoked;
    bool owned;
    uint8_t guard_version;
    uint64_t run_token_highwater;
    uint64_t operation_id_highwater; /**< Read-only current admission highwater. */
    uint64_t previous_closed_token;
    uint64_t config_revision;
    uint8_t bound_config_digest[IRR_OPERATION_STORE_DIGEST_BYTES];
    bool rebind_pending;
    uint64_t rebind_revision;
    uint8_t rebind_digest[IRR_OPERATION_STORE_DIGEST_BYTES];
    irr_time_us opened_us;
    irr_operation_store_close_t close;
} irr_operation_store_run_state_t;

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
    irr_operation_store_run_state_t run_state;
    irr_operation_store_status_t status; /**< Last status. */
    irr_operation_store_policy_fn policy_callback; /**< Owner's strict policy codec. */
    void *policy_ctx;         /**< Borrowed callback context. */
    bool budget_required;
    bool bootstrap_only;     /**< Identity, fresh budget and validated pristine policy prefix only. */
    irr_operation_budget_t *budget_workspace;
    irr_operation_budget_projection_t *budget;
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

bool irr_operation_store_set_budget_workspace(irr_operation_store_t *store,
    irr_operation_budget_t *workspace);
/** @brief Set before recover. Legacy history stays readable but grants no budget authority. */
bool irr_operation_store_require_budget(irr_operation_store_t *store, bool required);
bool irr_operation_budget_profile_valid(const irr_operation_budget_profile_t *profile);
/**
 * @brief Commit an explicit fresh identity-only profile, or assert the existing
 * frozen profile exactly. No defaults, authority migration or automatic refill.
 * A failed/incomplete batch fences the writer and cannot publish a profile.
 */
irr_operation_store_status_t irr_operation_store_configure_budget(
    irr_operation_store_t *store, const irr_operation_budget_profile_t *profile,
    bool explicit_provision);
/** @brief Initial measured inventory only; explicit fresh provisioning, never startup refill. */
irr_operation_store_status_t irr_operation_store_reconcile_tank(
    irr_operation_store_t *store, uint64_t water_ul, irr_time_us now_us,
    bool explicit_provision);
/** @brief Durable unknown-downtime rebase; permitted suspended, never restores authority. */
irr_operation_store_status_t irr_operation_store_rebase_budget(
    irr_operation_store_t *store, irr_time_us now_us);
/**
 * @brief Pure accounting preflight before local policy spending; duplicate first.
 * Candidate preparation uses the store-selected next ID without publishing it
 * or spending water. ADMIT repeats preparation and atomically commits v5 before
 * publishing the real reservation. No separate budget-reserve record exists.
 */
irr_operation_store_status_t irr_operation_store_check_budget(
    irr_operation_store_t *store, const irr_operation_admission_t *admission,
    irr_time_us now_us);
bool irr_operation_store_budget_snapshot(const irr_operation_store_t *store,
    irr_budget_t *out);
bool irr_operation_store_budget_profile(const irr_operation_store_t *store,
    irr_operation_budget_profile_t *out);

/** @brief Install the borrowed strict codec before recovery; no schema guessing. */
bool irr_operation_store_set_policy_callback(irr_operation_store_t *store,
    irr_operation_store_policy_fn callback, void *ctx);

/**
 * @brief Append owner-encoded policy evidence through the same durable writer.
 * Requires live ownership and validated payload, except validated pristine
 * first-guard baseline or a fenced, exact prepared rebind policy projection.
 * Ambiguous writes fence the store.
 * Full storage refuses; no policy checkpoint, compaction or recovery-clear claim.
 */
irr_operation_store_status_t irr_operation_store_append_policy(
    irr_operation_store_t *store, const uint8_t *payload, uint8_t len);

/**
 * @brief Explicitly replay validated policy records in journal order.
 * Readable suspended stores permit restoration, never actuation. The owner must
 * reset its projection before visiting and discard it if any record fails.
 * Codec validation also runs on recover/key lookup without restoring state.
 */
irr_operation_store_status_t irr_operation_store_visit_policy(irr_operation_store_t *store);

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

/** Revoke RAM immediately, then persist revocation even while CLOSED. */
irr_operation_store_status_t irr_operation_store_suspend_run_durable(
    irr_operation_store_t *store, irr_time_us now_us);
/** Qualified first v2 OPEN or next OPEN; atomically includes conservative rebase. */
irr_operation_store_status_t irr_operation_store_open_next_run(
    irr_operation_store_t *store, const irr_operation_store_open_t *request,
    uint64_t *out_run_id);
/** Caller must first qualify configuration, final policy and quiescence evidence. */
irr_operation_store_status_t irr_operation_store_close_run(
    irr_operation_store_t *store, const irr_operation_store_close_t *evidence);
/** Explicit cold idle recovery. Exact prior token/highwater/config; never owns or enables.
 * Repeating the exact committed evidence is idempotent, including after restart.
 * The owner qualifies retained policy and fresh session-bound quiescence. */
irr_operation_store_status_t irr_operation_store_recover_run(
    irr_operation_store_t *store, const irr_operation_store_close_t *evidence);
bool irr_operation_store_run_state(const irr_operation_store_t *store,
    irr_operation_store_run_state_t *out);
/** Prepare before config journal mutation; resolve only exact old/new config after policy flush.
 * Resolution while cold never grants ownership. An unresolved prepare fences admission. */
irr_operation_store_status_t irr_operation_store_prepare_rebind(irr_operation_store_t *store,
    uint64_t revision, const uint8_t digest[32]);
irr_operation_store_status_t irr_operation_store_resolve_rebind(irr_operation_store_t *store,
    uint64_t revision, const uint8_t digest[32]);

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
 * recoverable without invented binding or reservation evidence. Unkeyed
 * diagnostic envelopes write v2/v4; budget-authoritative envelopes write v5.
 * DUPLICATE returns original ID/current retained view without appending. It is
 * not a fresh admission and must never cause another dispatch or budget charge.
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
 * @brief Read the original full entry by nonzero key and compare logical intent.
 *
 * OK means found, CONFLICT means different intent, KEY_NOT_RETAINED means absent
 * from the complete retained journal (not an evicted known key). Suspended but
 * readable stores allow this query. Ambiguous/unreadable storage refuses it.
 * Outputs are unchanged on error. This query never grants dispatch authority.
 * admit returns DUPLICATE with original ID/view before ownership/time gates;
 * callers must not reserve, charge or dispatch again. Query before owner policy
 * admission to avoid repeating those effects. Key zero remains legacy/internal
 * only pending owner integration; external manual admission must require a key.
 */
irr_operation_store_status_t irr_operation_store_lookup_key(
    irr_operation_store_t *store, const irr_operation_request_t *request,
    irr_operation_store_entry_t *out_entry);

/**
 * @brief Find original keyed evidence without comparing newly derived inputs.
 * The owner must compare every actual client-supplied intent field itself.
 * Same read-only and error-output guarantees as lookup_key.
 */
irr_operation_store_status_t irr_operation_store_find_key(
    irr_operation_store_t *store, const irr_operation_key_t *key,
    irr_operation_store_entry_t *out_entry);

/**
 * @brief Find full retained evidence by operation ID, including unkeyed history.
 *
 * Scans and strictly validates the complete retained journal even for a cached
 * result. OK returns the current entry, including terminals evicted from RAM;
 * NOT_FOUND means absent, ARGUMENT rejects zero ID or NULL pointers. Suspended
 * readable stores permit this read without granting dispatch authority. Storage
 * or corrupt evidence fences the store. Output is unchanged on every failure;
 * policy callbacks validate with apply=false, never restore state here.
 */
irr_operation_store_status_t irr_operation_store_find_id(
    irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_store_entry_t *out_entry);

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
