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
#include <stddef.h>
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

/* ---- durable informational fault acknowledgements (WUI-24) ------------- */

/** @brief Maximum acknowledgement entries retained in the bounded RAM table. */
#define IRR_OPERATION_STORE_FAULT_ACK_CAPACITY 32u
/** @brief Maximum exact fault-code bytes (wire and journal payload). */
#define IRR_OPERATION_STORE_FAULT_CODE_MAX 48u
/** @brief Fault acknowledgement payload schema version. */
#define IRR_OPERATION_STORE_FAULT_ACK_VERSION 1u

/** @brief Acknowledgement source: WC controller (serial must be zero). */
#define IRR_OPERATION_FAULT_SOURCE_WC 0u
/** @brief Acknowledgement source: PC (serial must be nonzero). */
#define IRR_OPERATION_FAULT_SOURCE_PC 1u
/** @brief Acknowledgement source: VC (serial must be nonzero). */
#define IRR_OPERATION_FAULT_SOURCE_VC 2u
/** @brief Owner-source lifecycle events (serial must be zero). */
#define IRR_OPERATION_FAULT_SOURCE_OWNER 3u

/**
 * @brief Exact key identifying one fault acknowledgement.
 *
 * Keys are compared byte-for-byte on source, serial and the exact code bytes.
 * KEYS ARE INFORMATIONAL ONLY: they never suppress faults, readiness, safety,
 * disarm or control. A fault that reappears after a clear needs a new ack.
 */
typedef struct {
    uint8_t source;  /**< IRR_OPERATION_FAULT_SOURCE_* */
    uint32_t serial; /**< Zero only for WC; nonzero for PC/VC. */
    uint8_t code_len; /**< 1..IRR_OPERATION_STORE_FAULT_CODE_MAX */
    uint8_t code[IRR_OPERATION_STORE_FAULT_CODE_MAX]; /**< Exact code bytes. */
} irr_operation_fault_key_t;

/** @brief One durable acknowledgement with its owner monotonic instant. */
typedef struct {
    uint8_t source;  /**< IRR_OPERATION_FAULT_SOURCE_* */
    uint32_t serial; /**< Zero only for WC; nonzero for PC/VC. */
    uint8_t code_len; /**< 1..IRR_OPERATION_STORE_FAULT_CODE_MAX */
    uint8_t code[IRR_OPERATION_STORE_FAULT_CODE_MAX]; /**< Exact code bytes. */
    irr_time_us acked_us; /**< Valid owner monotonic time of the durable ack. */
} irr_operation_fault_ack_t;

/* ---- per-sensor soil calibration (WUI-13 first slice) ------------------- */

/** @brief Maximum sensors with a retained current calibration record. */
#define IRR_OPERATION_STORE_CALIBRATION_CAPACITY 16u
/** @brief Soil calibration payload schema version. */
#define IRR_OPERATION_STORE_CALIBRATION_VERSION 1u
/** @brief Encoded v1 calibration payload size in bytes (<= 160). */
#define IRR_OPERATION_STORE_CALIBRATION_SIZE 28u
/** @brief Calibration source: explicit operator entry (never device readback). */
#define IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR 1u
/** @brief Maximum dry/wet reference in per mille. */
#define IRR_OPERATION_CALIBRATION_PERMILLE_MAX 1000u
/** @brief Minimum accepted gain in per mille (1000 = 1x). */
#define IRR_OPERATION_CALIBRATION_GAIN_MIN 1u
/** @brief Maximum accepted gain in per mille. */
#define IRR_OPERATION_CALIBRATION_GAIN_MAX 4000u
/** @brief Minimum accepted signed offset in per mille. */
#define IRR_OPERATION_CALIBRATION_OFFSET_MIN (-1000)
/** @brief Maximum accepted signed offset in per mille. */
#define IRR_OPERATION_CALIBRATION_OFFSET_MAX 1000

/**
 * @brief One retained current calibration for a soil sensor.
 *
 * Revisions are independent and monotonic per sensor_serial. An identical
 * capture never appends and returns the existing revision. The record is
 * informational calibration evidence only: it never grants authority or
 * changes run/safety/budget/dispatch state.
 */
typedef struct {
    uint32_t sensor_serial;   /**< Nonzero soil sensor serial. */
    uint16_t dry_permille;    /**< Dry reference, 0..1000. */
    uint16_t wet_permille;    /**< Wet reference, 0..1000 and greater than dry. */
    uint16_t gain_permille;   /**< Gain, 1..4000 (1000 = 1x). */
    int32_t offset_permille;  /**< Signed offset, -1000..1000. */
    irr_time_us captured_us;  /**< Valid owner monotonic capture instant. */
    uint32_t revision;        /**< Nonzero per-sensor revision. */
    uint8_t source;           /**< IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR. */
} irr_operation_calibration_t;

/* ---- canonical event stream (WUI-20 first slice) ------------------------ */

/** @brief Maximum canonical events retained in the bounded RAM ring. */
#define IRR_OPERATION_STORE_EVENT_CAPACITY 64u
/** @brief Maximum exact code bytes in one canonical event (wire and payload). */
#define IRR_OPERATION_STORE_EVENT_CODE_MAX 32u
/** @brief Maximum distinct keys in the replay-derived fault-presence map. */
#define IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY 32u
/** @brief Canonical event payload schema version. */
#define IRR_OPERATION_STORE_EVENT_VERSION 3u
/** @brief Unknown/not-applicable canonical event volume sentinel. */
#define IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN UINT64_MAX
/** @brief Canonical event payload header bytes: version,type,severity,source,serial,code_len. */
#define IRR_OPERATION_STORE_EVENT_HEADER_SIZE 9u
/** @brief Trailing link bytes: little-endian u64 (0 = no link). */
#define IRR_OPERATION_STORE_EVENT_LINK_SIZE 8u
/** @brief Trailing volume bytes: little-endian u64 (MAX = unknown). */
#define IRR_OPERATION_STORE_EVENT_VOLUME_SIZE 8u
/** @brief Maximum encoded canonical event payload (v3, always <= 160 bytes). */
#define IRR_OPERATION_STORE_EVENT_MAX_PAYLOAD \
    (IRR_OPERATION_STORE_EVENT_HEADER_SIZE + IRR_OPERATION_STORE_EVENT_CODE_MAX + 8u + \
     IRR_OPERATION_STORE_EVENT_LINK_SIZE + IRR_OPERATION_STORE_EVENT_VOLUME_SIZE)

/** @brief Canonical event types (upgrade-only; never renumber). */
#define IRR_OPERATION_EVENT_FAULT_RAISED 1u
#define IRR_OPERATION_EVENT_FAULT_CLEARED 2u
#define IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED 3u
#define IRR_OPERATION_EVENT_OPERATION_ADMITTED 4u
#define IRR_OPERATION_EVENT_OPERATION_STARTED 5u
#define IRR_OPERATION_EVENT_OPERATION_TERMINAL 6u
#define IRR_OPERATION_EVENT_CONFIG_COMMITTED 7u
#define IRR_OPERATION_EVENT_CONFIG_RESET 8u

/** @brief Canonical event severities (upgrade-only; never renumber). */
#define IRR_OPERATION_EVENT_SEVERITY_UNKNOWN 0u
#define IRR_OPERATION_EVENT_SEVERITY_INFO 1u
#define IRR_OPERATION_EVENT_SEVERITY_WARNING 2u
#define IRR_OPERATION_EVENT_SEVERITY_ERROR 3u
#define IRR_OPERATION_EVENT_SEVERITY_CRITICAL 4u

/** @brief One canonical timeline event. event_id is the journal record sequence. */
typedef struct {
    uint64_t event_id; /**< Journal sequence returned on append. */
    uint8_t event_type; /**< IRR_OPERATION_EVENT_*. */
    uint8_t severity; /**< IRR_OPERATION_EVENT_SEVERITY_*. */
    uint8_t source; /**< IRR_OPERATION_FAULT_SOURCE_*. */
    uint32_t serial; /**< Zero only for WC; nonzero for PC/VC. */
    uint8_t code_len; /**< 1..IRR_OPERATION_STORE_EVENT_CODE_MAX */
    uint8_t code[IRR_OPERATION_STORE_EVENT_CODE_MAX]; /**< Exact code bytes. */
    irr_time_us time_us; /**< Valid owner monotonic instant. */
    uint64_t link; /**< Operation ID or config revision; 0 when none. */
    /**
     * @brief Canonical measured volume in microlitres.
     *
     * Known only for terminal operation events whose committed result carried a
     * qualified common-meter volume. Zero is a known zero; sentinel means the
     * volume is explicitly unknown/not applicable. History payloads v1/v2 and
     * all non-terminal/fault/config events decode as unknown.
     */
    uint64_t volume_ul;
    bool volume_known; /**< false exactly when volume_ul is the sentinel. */
} irr_operation_store_event_t;

/**
 * @brief One replay-derived fault-presence key.
 *
 * Presence is not authority: it tracks which keys are currently raised for the
 * purpose of emitting transition events. It never suppresses faults or gates
 * readiness, safety, disarm, budget or dispatch.
 */
typedef struct {
    uint8_t source; /**< IRR_OPERATION_FAULT_SOURCE_*. */
    uint32_t serial; /**< Zero only for WC; nonzero for PC/VC. */
    uint8_t code_len; /**< 1..IRR_OPERATION_STORE_EVENT_CODE_MAX */
    uint8_t code[IRR_OPERATION_STORE_EVENT_CODE_MAX]; /**< Exact code bytes. */
} irr_operation_fault_presence_t;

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
    /** Bounded durable informational acks, rebuilt by recovery in journal order. */
    irr_operation_fault_ack_t fault_acks[IRR_OPERATION_STORE_FAULT_ACK_CAPACITY];
    uint32_t fault_ack_count; /**< Populated acknowledgement entries. */
    /** Bounded canonical event ring, rebuilt by recovery in journal order. */
    irr_operation_store_event_t events[IRR_OPERATION_STORE_EVENT_CAPACITY];
    uint32_t event_count; /**< Events currently retained. */
    uint32_t event_next; /**< Next write slot in the circular ring. */
    bool event_truncated; /**< Older retained events were dropped from RAM. */
    /** Fault-presence keys derived from raised/cleared replay in journal order. */
    irr_operation_fault_presence_t fault_presence[IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY];
    uint32_t fault_presence_count; /**< Populated presence entries. */
    /** Current per-sensor soil calibrations, rebuilt by recovery, serial-sorted. */
    irr_operation_calibration_t soil_calibrations[IRR_OPERATION_STORE_CALIBRATION_CAPACITY];
    uint32_t soil_calibration_count; /**< Populated calibration entries. */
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

/**
 * @brief Durably record one informational fault acknowledgement.
 *
 * The record is appended through the sole journal writer; success means write,
 * sync and readback completed, exactly like other durable evidence. The ack is
 * informational: it never suppresses faults, readiness, safety, disarm or
 * control, and a reappearing fault needs a new ack. Acknowledging a fault that
 * is not currently present is accepted; the next valid observation prunes it.
 *
 * Refused without appending when the store is not recovered/ready, when a
 * budget configuration batch is open, or when required identity has not yet
 * been observed. A journal append failure fences readiness through the same
 * path as other writers. Closed and rebind-pending states permit the auxiliary
 * record; recovery allow-lists treat it as auxiliary evidence.
 *
 * @param store     Store.
 * @param source    IRR_OPERATION_FAULT_SOURCE_*.
 * @param serial    Zero only for WC; nonzero for PC/VC.
 * @param code      Exact code bytes (printable ASCII, 1..48).
 * @param code_len  Number of code bytes.
 * @param now_us    Valid owner monotonic instant.
 * @return          Status code.
 */
irr_operation_store_status_t irr_operation_store_fault_ack(
    irr_operation_store_t *store, uint8_t source, uint32_t serial,
    const char *code, uint8_t code_len, irr_time_us now_us);

/**
 * @brief Durably clear stored acknowledgements absent from @p observed.
 *
 * Every stored key is compared byte-for-byte against the caller-owned observed
 * array. Unobserved keys get a CLEAR record and leave the RAM table in one
 * bounded pass; no heap allocation is performed. Ordering of the remaining
 * entries is preserved. No auto-prune happens on recovery. A failed append
 * fences readiness and stops the pass without corrupting the table.
 *
 * @param store     Store.
 * @param observed  Caller-owned keys to retain (may be NULL when count is 0).
 * @param count     Number of observed keys.
 * @return          Status code.
 */
irr_operation_store_status_t irr_operation_store_fault_ack_prune(
    irr_operation_store_t *store, const irr_operation_fault_key_t *observed,
    size_t count);

/**
 * @brief Copy the bounded acknowledgement table in stable insertion order.
 *
 * Replacement of an existing key keeps its position. @p out_count receives the
 * total retained count even when it exceeds @p cap; only @p cap entries are
 * copied. Pure read: no media writes and no run/safety state changes.
 *
 * @param store      Store.
 * @param out        Destination array (may be NULL when cap is 0).
 * @param cap        Destination capacity in entries.
 * @param out_count  Receives the retained count (required).
 * @return           Status code.
 */
irr_operation_store_status_t irr_operation_store_fault_ack_list(
    const irr_operation_store_t *store, irr_operation_fault_ack_t *out,
    size_t cap, size_t *out_count);

/**
 * @brief Pure exact-key lookup of one retained acknowledgement.
 *
 * @param store  Store.
 * @param key    Exact key.
 * @param out    Receives the acknowledgement.
 * @return       true when present.
 */
bool irr_operation_store_fault_ack_get(const irr_operation_store_t *store,
    const irr_operation_fault_key_t *key, irr_operation_fault_ack_t *out);

/**
 * @brief Exact source/serial/code key equality.
 *
 * Ordering never affects equality; all code bytes are significant.
 *
 * @param a  First key.
 * @param b  Second key.
 * @return   true when both keys identify the same acknowledgement.
 */
bool irr_operation_store_fault_key_match(const irr_operation_fault_key_t *a,
    const irr_operation_fault_key_t *b);

/* ---- per-sensor soil calibration (WUI-13 first slice) ------------------- */

/**
 * @brief Durably capture one operator-entered soil calibration.
 *
 * Values are validated before any write: sensor_serial nonzero; dry/wet in
 * 0..1000 with dry < wet; gain 1..4000; offset -1000..1000; a valid owner
 * monotonic captured_us. A first capture appends revision 1; a later capture
 * appends the sensor's next revision only when at least one calibration value
 * changes. An identical capture (ignoring captured_us) appends nothing, returns
 * the existing revision and reports @p out_unchanged true. A full table refuses
 * a new sensor with FULL but still allows in-place updates of retained sensors.
 *
 * Refused without appending when the store is not recovered/ready, when a
 * budget configuration batch is open, or when required identity has not yet
 * been observed. A journal append failure fences readiness through the normal
 * writer path. Closed and rebind-pending states permit this auxiliary record.
 * The record never alters run state, IDs, dispatch, run guard, policy, budget
 * or media sequencing beyond its own journal append.
 *
 * @param store          Store.
 * @param sensor_serial  Nonzero soil sensor serial.
 * @param dry_permille   Dry reference, 0..1000.
 * @param wet_permille   Wet reference, 0..1000 and greater than @p dry_permille.
 * @param gain_permille  Gain, 1..4000 (1000 = 1x).
 * @param offset_permille Signed offset, -1000..1000.
 * @param captured_us    Valid owner monotonic capture instant.
 * @param out            Receives the current record (optional).
 * @param out_unchanged  Receives true when an identical record already existed
 *                       and no new append happened (optional).
 * @return               OK when a new revision was appended; DUPLICATE when the
 *                       identical current record was returned without appending;
 *                       otherwise a typed error.
 */
irr_operation_store_status_t irr_operation_store_capture_soil_calibration(
    irr_operation_store_t *store, uint32_t sensor_serial, uint16_t dry_permille,
    uint16_t wet_permille, uint16_t gain_permille, int32_t offset_permille,
    irr_time_us captured_us, irr_operation_calibration_t *out,
    bool *out_unchanged);

/**
 * @brief Pure copy of the bounded current calibration table in serial order.
 *
 * No media writes and no run/safety/budget state changes. @p out_count receives
 * the retained count even when it exceeds @p cap; only @p cap entries are copied.
 *
 * @param store      Store.
 * @param out        Destination array (may be NULL when @p cap is 0).
 * @param cap        Destination capacity in entries.
 * @param out_count  Receives the retained count (required).
 * @return           Status code.
 */
irr_operation_store_status_t irr_operation_store_soil_calibration_list(
    const irr_operation_store_t *store, irr_operation_calibration_t *out,
    size_t cap, size_t *out_count);

/**
 * @brief Pure lookup of one retained current calibration by sensor serial.
 *
 * @param store          Store.
 * @param sensor_serial  Nonzero soil sensor serial.
 * @param out            Receives the record.
 * @return               true when present.
 */
bool irr_operation_store_soil_calibration_get(const irr_operation_store_t *store,
    uint32_t sensor_serial, irr_operation_calibration_t *out);

/* ---- canonical event stream (WUI-20 first slice) ------------------------ */

/**
 * @brief Durably append one canonical event through the sole journal writer.
 *
 * event_id is the assigned journal sequence. Severity is a typed canonical
 * value; source/serial follow the fault key rules (WC serial must be zero,
 * PC/VC serial nonzero) and the code is 1..32 exact printable ASCII bytes.
 * This entry point encodes v3 with no link and an explicitly unknown volume.
 * Raised events insert the replay-derived presence key; cleared events remove
 * it; acknowledged events leave presence unchanged.
 *
 * Refused without appending when the store is not recovered/ready, when a
 * budget configuration batch is open, or when required identity has not been
 * observed. A journal append failure fences readiness through the normal path.
 * Closed and rebind-pending states permit this auxiliary record.
 *
 * @param store       Store.
 * @param event_type  IRR_OPERATION_EVENT_*.
 * @param severity    IRR_OPERATION_EVENT_SEVERITY_*.
 * @param source      IRR_OPERATION_FAULT_SOURCE_*.
 * @param serial      Zero only for WC; nonzero for PC/VC.
 * @param code        Exact code bytes (printable ASCII, 1..32).
 * @param code_len    Number of code bytes.
 * @param now_us      Valid owner monotonic instant.
 * @param out_event_id Receives the journal sequence (optional).
 * @return            Status code.
 */
irr_operation_store_status_t irr_operation_store_event_append(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    irr_time_us now_us, uint64_t *out_event_id);

/**
 * @brief Durably append one canonical event carrying an operation/revision link.
 *
 * Payload v3 writes trailing little-endian u64 link and volume fields. The
 * volume is always the unknown sentinel here; zero means no link and is only
 * valid for fault lifecycle events. Owner operation/config events require a
 * nonzero link and source IRR_OPERATION_FAULT_SOURCE_OWNER with serial zero.
 * Decoding accepts historical v1 payloads with an implicit zero link/unknown
 * volume and v2 payloads with a link and unknown volume.
 *
 * @param store       Store.
 * @param event_type  IRR_OPERATION_EVENT_*.
 * @param severity    IRR_OPERATION_EVENT_SEVERITY_*.
 * @param source      IRR_OPERATION_FAULT_SOURCE_*.
 * @param serial      Zero for WC/owner; nonzero for PC/VC.
 * @param code        Exact code bytes (printable ASCII, 1..32).
 * @param code_len    Number of code bytes.
 * @param link        Operation ID or committed revision; 0 = no link.
 * @param now_us      Valid owner monotonic instant.
 * @param out_event_id Receives the journal sequence (optional).
 * @return            Status code.
 */
irr_operation_store_status_t irr_operation_store_event_append_linked(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    uint64_t link, irr_time_us now_us, uint64_t *out_event_id);

/**
 * @brief Durably append one canonical event with an explicit volume.
 *
 * Only terminal operation events may carry a known volume
 * (0..UINT64_MAX-1); zero is a known zero. Every other event type, and any
 * unknown terminal volume, must pass IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN.
 * The encoder always writes v3. Recovery never emits or rewrites events.
 *
 * @param store       Store.
 * @param event_type  IRR_OPERATION_EVENT_*.
 * @param severity    IRR_OPERATION_EVENT_SEVERITY_*.
 * @param source      IRR_OPERATION_FAULT_SOURCE_*.
 * @param serial      Zero for WC/owner; nonzero for PC/VC.
 * @param code        Exact code bytes (printable ASCII, 1..32).
 * @param code_len    Number of code bytes.
 * @param link        Operation ID or committed revision; 0 = no link.
 * @param volume_ul   Measured volume or the unknown sentinel.
 * @param now_us      Valid owner monotonic instant.
 * @param out_event_id Receives the journal sequence (optional).
 * @return            Status code.
 */
irr_operation_store_status_t irr_operation_store_event_append_volume(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    uint64_t link, uint64_t volume_ul, irr_time_us now_us,
    uint64_t *out_event_id);

/**
 * @brief Pure bounded newest-first listing of retained canonical events.
 *
 * When @p have_cursor is false the page starts at the newest retained event.
 * When it is true only events with event_id strictly less than @p cursor are
 * returned. At most @p limit entries (clamped to capacity) are copied into
 * @p out. @p out_next_cursor receives the event ID at which a following page
 * resumes, or zero when no older retained event remains. @p out_retained
 * receives the retained count and @p out_truncated is true when older events
 * were dropped from the ring (a retention gap). No media writes, no allocation
 * and no run/safety/readiness state changes occur.
 *
 * @param store           Store.
 * @param have_cursor     Whether @p cursor is an explicit lower event ID.
 * @param cursor          Exclusive upper event ID for the page.
 * @param limit           Requested page size (0 is treated as capacity).
 * @param out             Destination array (may be NULL when @p cap is 0).
 * @param cap             Destination capacity in entries.
 * @param out_count       Receives copied entry count (required).
 * @param out_next_cursor Receives the resume event ID or zero (required).
 * @param out_retained    Receives the retained event count (required).
 * @param out_truncated   Receives the retention-gap flag (required).
 * @return                Status code.
 */
irr_operation_store_status_t irr_operation_store_event_list(
    const irr_operation_store_t *store, bool have_cursor, uint64_t cursor,
    size_t limit, irr_operation_store_event_t *out, size_t cap,
    size_t *out_count, uint64_t *out_next_cursor, size_t *out_retained,
    bool *out_truncated);

/**
 * @brief Emit fault transition events from valid observed keys.
 *
 * Compares the replay-derived presence map with @p observed (bounded to
 * IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY keys). New keys append
 * fault_raised and enter presence; stored keys absent from @p observed append
 * fault_cleared and leave presence; acknowledged keys never change presence.
 * Duplicate observations emit nothing. Callers must pass only keys from
 * known-online, valid evidence. A failed append is returned and fences the
 * store through the normal writer path; earlier events remain durable.
 *
 * @param store     Store.
 * @param observed  Caller-owned exact keys (may be NULL when @p count is 0).
 * @param count     Number of observed keys (maximum 32).
 * @return          Status code.
 */
irr_operation_store_status_t irr_operation_store_fault_events(
    irr_operation_store_t *store, const irr_operation_fault_key_t *observed,
    size_t count);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_DATA_OPERATION_STORE_H */
