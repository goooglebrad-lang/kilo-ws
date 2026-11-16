#ifndef IRR_SHARED_CONTROL_OPERATION_H
#define IRR_SHARED_CONTROL_OPERATION_H

/**
 * @file operation.h
 * @brief Operation identity and lifecycle contract (GP-03).
 *
 * @req SYS-T-003
 * @req SYS-T-005
 *
 * An operation is a single admitted unit of work on one hydraulic authority.
 * It is identified by a durable monotonically allocated 64-bit ID (never reused
 * after restart) and carries a request, an observed view, and an explicit
 * rejection reason. Phase and outcome are kept separate: a terminal phase does
 * not imply a successful outcome, and an uncertain isolation is an outcome, not
 * a phase.
 *
 * Requesters never supply raw actuator addresses; they reference a stable zone
 * ID and let the arbiter resolve the commissioned binding.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/control/time.h"
#include "shared/control/zone.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Durable monotonically allocated operation ID; 0 means "no operation". */
typedef uint64_t irr_operation_id_t;
/** @brief Sentinel operation ID meaning "no operation". */
#define IRR_OPERATION_ID_NONE 0ull

/** @brief Opaque client retry identity; all zero means legacy/internal unkeyed. */
typedef struct {
    uint8_t bytes[16];
} irr_operation_client_key_t;
/** @brief Public owner-facing spelling of a client operation key. */
typedef irr_operation_client_key_t irr_operation_key_t;

/** @brief True for a nonzero 128-bit client key. */
bool irr_operation_client_key_valid(const irr_operation_client_key_t *key);

/**
 * @brief Sentinel for a volume that was not observed or cannot be bounded.
 *
 * It is not a measurement and must never be summed, averaged or interpreted as
 * zero. The durable operation store encodes volumes as plain uint64_t values,
 * so this marker round-trips through the existing schema without a format
 * change.
 */
#define IRR_OPERATION_VOLUME_UNKNOWN UINT64_MAX

/** @brief What caused an operation to be admitted. */
typedef enum {
    IRR_OP_TRIGGER_SCHEDULED = 0,   /**< Recurrence schedule. */
    IRR_OP_TRIGGER_MOISTURE = 1,    /**< Moisture campaign. */
    IRR_OP_TRIGGER_MANUAL = 2,      /**< Operator command. */
    IRR_OP_TRIGGER_MAINTENANCE = 3, /**< Validated maintenance kind, not a fake zone. */
    IRR_OP_TRIGGER_SELF_TEST = 4,   /**< Self-test. */
    IRR_OP_TRIGGER_UPDATE = 5       /**< Firmware update. */
} irr_operation_trigger_t;

/** @brief Operation lifecycle phase. */
typedef enum {
    IRR_OP_PHASE_VALIDATING = 0, /**< Validating the request. */
    IRR_OP_PHASE_PERSISTING = 1, /**< Persisting admission. */
    IRR_OP_PHASE_QUEUED = 2,     /**< Queued behind another operation. */
    IRR_OP_PHASE_PREPARING = 3,  /**< Preparing actuators. */
    IRR_OP_PHASE_OPENING = 4,    /**< Opening valves. */
    IRR_OP_PHASE_STARTING = 5,   /**< Starting the pump. */
    IRR_OP_PHASE_DELIVERING = 6, /**< Delivering water. */
    IRR_OP_PHASE_STOPPING = 7,   /**< Stopping delivery. */
    IRR_OP_PHASE_ISOLATING = 8,  /**< Isolating the hydraulic path. */
    IRR_OP_PHASE_FINALIZING = 9, /**< Final settlement/persistence. */
    IRR_OP_PHASE_TERMINAL = 10   /**< No further transitions. */
} irr_operation_phase_t;

/** @brief Final outcome; independent of the terminal phase. */
typedef enum {
    IRR_OP_OUTCOME_NONE = 0,      /**< Still in progress. */
    IRR_OP_OUTCOME_SUCCESS = 1,   /**< Delivered successfully. */
    IRR_OP_OUTCOME_CANCELLED = 2, /**< Cancelled before delivery. */
    IRR_OP_OUTCOME_FAILED = 3,    /**< Failed. */
    IRR_OP_OUTCOME_UNCERTAIN = 4  /**< Outcome could not be established. */
} irr_operation_outcome_t;

/** @brief Reason an admission request was rejected. */
typedef enum {
    IRR_OP_REJECT_NONE = 0,             /**< Not rejected. */
    IRR_OP_REJECT_INVALID_TARGET = 1,   /**< Invalid zone/binding. */
    IRR_OP_REJECT_REVISION = 2,         /**< Configuration revision mismatch. */
    IRR_OP_REJECT_NOT_READY = 3,        /**< System not ready. */
    IRR_OP_REJECT_CAPABILITY = 4,       /**< Capability missing. */
    IRR_OP_REJECT_WINDOW = 5,           /**< Outside the eligible window. */
    IRR_OP_REJECT_BUDGET = 6,           /**< Water budget unavailable. */
    IRR_OP_REJECT_SCOPE_CONFLICT = 7,   /**< Another operation owns the scope. */
    IRR_OP_REJECT_DUPLICATE = 8,        /**< Duplicate request. */
    IRR_OP_REJECT_STORAGE = 9,          /**< Durable admission failed. */
    IRR_OP_REJECT_FULL = 10,            /**< Queue/ledger full. */
    IRR_OP_REJECT_EXPIRED = 11,         /**< Request expired. */
    IRR_OP_REJECT_SUSPENDED = 12        /**< Operation suspended. */
} irr_operation_rejection_t;

/**
 * @brief A request to admit an operation.
 *
 * `window_start/close` bound eligibility; `expiry_us` bounds new admission and
 * dispatch, not retained-key identity. No raw actuator addresses: the arbiter
 * resolves the zone binding from `zone_id`.
 */
typedef struct {
    irr_operation_trigger_t trigger;      /**< Admission trigger. */
    irr_zone_id_t zone_id;                /**< Target zone. */
    uint32_t expected_config_revision;    /**< Expected configuration revision. */
    uint64_t requested_volume_ul;         /**< Total dose, microlitres. */
    irr_time_us window_start_us;          /**< IRR_TIME_NEVER = no start bound. */
    irr_time_us window_close_us;          /**< IRR_TIME_NEVER = no close bound. */
    irr_time_us expiry_us;                /**< Owner-derived admission/dispatch deadline. */
    int64_t civil_open_epoch_s;           /**< Optional civil open, epoch seconds. */
    int64_t civil_close_epoch_s;          /**< Optional civil close, epoch seconds. */
    irr_operation_client_key_t client_key; /**< Durable client retry key. */
    bool derived_window;                  /**< Owner-derived manual monotonic window. */
} irr_operation_request_t;

/**
 * @brief Compare logical intent, not freshly derived admission timing.
 *
 * Scope is the trusted owner's external identity plus client_key. The owner
 * authenticates/namespaces keys; this is not a caller authentication token.
 * Compare trigger, zone, revision, volume, civil bounds, derived_window and
 * explicit monotonic windows. Only keyed manual requests may mark windows as
 * derived. expiry_us is an owner-derived admission deadline, never user intent;
 * user-specified eligibility must use explicit window/civil fields. Binding and
 * reservation are owner-derived evidence, not retry inputs. Keys never expire
 * into new admissions while this journal is retained.
 */
bool irr_operation_request_same_intent(const irr_operation_request_t *a,
                                     const irr_operation_request_t *b);

/**
 * @brief The observed view of an operation.
 *
 * Timestamps use IRR_TIME_NEVER for "not yet". Volumes are never substituted
 * for one another: requested, reserved, common-meter (measured),
 * estimated-destination and uncertain are distinct.
 */
typedef struct {
    irr_operation_id_t id;                 /**< Operation ID. */
    irr_zone_id_t zone_id;                 /**< Target zone. */
    irr_operation_trigger_t trigger;       /**< Admission trigger. */
    irr_operation_phase_t phase;           /**< Current phase. */
    irr_operation_outcome_t outcome;       /**< Final outcome. */
    irr_operation_rejection_t rejection;   /**< Rejection reason. */
    irr_time_us accepted_us;               /**< Admission instant. */
    irr_time_us started_us;                /**< Delivery start instant. */
    irr_time_us finished_us;               /**< Terminal instant. */
    uint64_t requested_ul;                 /**< Requested volume. */
    uint64_t reserved_ul;                  /**< Reserved volume. */
    uint64_t common_meter_ul;              /**< Measured common-meter volume. */
    uint64_t estimated_destination_ul;     /**< Estimated destination volume. */
    uint64_t uncertain_ul;                 /**< Bounded uncertainty. */
    uint8_t isolation_quality;             /**< @ref irr_isolation_quality_t value. */
    uint16_t queue_position;               /**< Position while queued. */
    uint32_t effective_revision;           /**< Configuration revision used. */
    irr_operation_client_key_t client_key; /**< Original durable retry key. */
} irr_operation_view_t;

/** @brief Advertised queue capacity (shared contract; not admission authority). */
#define IRR_OPERATION_QUEUE_CAPACITY 4u
/** @brief Advertised history-view capacity (shared contract). */
#define IRR_OPERATION_HISTORY_VIEW_CAPACITY 16u

/** @brief Isolation evidence quality levels. */
typedef enum {
    IRR_ISOLATION_NONE = 0,       /**< No isolation evidence. */
    IRR_ISOLATION_ELECTRICAL = 1, /**< Electrical isolation evidence. */
    IRR_ISOLATION_HYDRAULIC = 2,  /**< Hydraulic isolation evidence. */
    IRR_ISOLATION_MECHANICAL = 3  /**< Mechanical isolation evidence. */
} irr_isolation_quality_t;

/**
 * @brief Validate an operation ID.
 * @param id  Operation ID.
 * @return    true when the ID is a non-zero allocated ID.
 */
bool irr_operation_id_valid(irr_operation_id_t id);

/**
 * @brief Validate an operation trigger value.
 * @param t  Trigger.
 * @return   true when defined.
 */
bool irr_operation_trigger_valid(irr_operation_trigger_t t);

/**
 * @brief Validate an operation phase value.
 * @param p  Phase.
 * @return   true when defined.
 */
bool irr_operation_phase_valid(irr_operation_phase_t p);

/**
 * @brief Validate an operation outcome value.
 * @param o  Outcome.
 * @return   true when defined.
 */
bool irr_operation_outcome_valid(irr_operation_outcome_t o);

/**
 * @brief Validate an operation rejection value.
 * @param r  Rejection reason.
 * @return   true when defined.
 */
bool irr_operation_rejection_valid(irr_operation_rejection_t r);

/**
 * @brief Validate an admission request.
 * @param r  Request.
 * @return   true when it references a valid zone and has a sane dose/window.
 */
bool irr_operation_request_valid(const irr_operation_request_t *r);

/**
 * @brief Validate an operation view.
 * @param v  View.
 * @return   true when it references a valid operation ID.
 */
bool irr_operation_view_valid(const irr_operation_view_t *v);

/**
 * @brief Test whether a value round-trips exactly as a JavaScript number.
 *
 * JavaScript numbers are exact only up to 2^53 - 1, so larger
 * IDs/counters/timestamps are serialized as decimal strings.
 *
 * @param v  Value.
 * @return   true when the value is inside the JS-safe integer range.
 */
bool irr_u64_fits_js_safe(uint64_t v);

/**
 * @brief Write a value as decimal text with no NUL terminator.
 * @param v    Value.
 * @param buf  Destination buffer.
 * @param cap  Destination capacity.
 * @return     Number of digits written, or 0 when the buffer is too small.
 */
size_t irr_u64_decimal(uint64_t v, char *buf, size_t cap);

/**
 * @brief Target self-check: exercises the validators so --gc-sections retains them.
 * @return 0 on success, nonzero on failure.
 */
int irr_operation_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_OPERATION_H */
