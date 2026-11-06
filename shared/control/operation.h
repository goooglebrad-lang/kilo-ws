#ifndef IRR_SHARED_CONTROL_OPERATION_H
#define IRR_SHARED_CONTROL_OPERATION_H

/*
 * Operation identity and lifecycle contract (GP-03).
 *
 * An operation is a single admitted unit of work on one hydraulic authority.
 * It is identified by a durable monotonically allocated 64-bit ID (never
 * reused after restart) and carries a request, an observed view, and an
 * explicit rejection reason. Phase and outcome are kept separate: a terminal
 * phase does not imply a successful outcome, and an uncertain isolation is an
 * outcome, not a phase.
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

/* Durable monotonically allocated operation ID; 0 means "no operation". */
typedef uint64_t irr_operation_id_t;
#define IRR_OPERATION_ID_NONE 0ull

/*
 * Sentinel for a volume that was not observed or cannot be bounded. It is not
 * a measurement and must never be summed, averaged or interpreted as zero.
 * The durable operation store encodes volumes as plain uint64_t values, so this
 * marker round-trips through the existing schema without a format change.
 */
#define IRR_OPERATION_VOLUME_UNKNOWN UINT64_MAX

typedef enum {
    IRR_OP_TRIGGER_SCHEDULED = 0,
    IRR_OP_TRIGGER_MOISTURE = 1,
    IRR_OP_TRIGGER_MANUAL = 2,
    IRR_OP_TRIGGER_MAINTENANCE = 3, /* validated operation kind, not a fake zone */
    IRR_OP_TRIGGER_SELF_TEST = 4,
    IRR_OP_TRIGGER_UPDATE = 5
} irr_operation_trigger_t;

typedef enum {
    IRR_OP_PHASE_VALIDATING = 0,
    IRR_OP_PHASE_PERSISTING = 1,
    IRR_OP_PHASE_QUEUED = 2,
    IRR_OP_PHASE_PREPARING = 3,
    IRR_OP_PHASE_OPENING = 4,
    IRR_OP_PHASE_STARTING = 5,
    IRR_OP_PHASE_DELIVERING = 6,
    IRR_OP_PHASE_STOPPING = 7,
    IRR_OP_PHASE_ISOLATING = 8,
    IRR_OP_PHASE_FINALIZING = 9,
    IRR_OP_PHASE_TERMINAL = 10
} irr_operation_phase_t;

typedef enum {
    IRR_OP_OUTCOME_NONE = 0,    /* still in progress */
    IRR_OP_OUTCOME_SUCCESS = 1,
    IRR_OP_OUTCOME_CANCELLED = 2,
    IRR_OP_OUTCOME_FAILED = 3,
    IRR_OP_OUTCOME_UNCERTAIN = 4
} irr_operation_outcome_t;

typedef enum {
    IRR_OP_REJECT_NONE = 0,
    IRR_OP_REJECT_INVALID_TARGET = 1,
    IRR_OP_REJECT_REVISION = 2,
    IRR_OP_REJECT_NOT_READY = 3,
    IRR_OP_REJECT_CAPABILITY = 4,
    IRR_OP_REJECT_WINDOW = 5,
    IRR_OP_REJECT_BUDGET = 6,
    IRR_OP_REJECT_SCOPE_CONFLICT = 7,
    IRR_OP_REJECT_DUPLICATE = 8,
    IRR_OP_REJECT_STORAGE = 9,
    IRR_OP_REJECT_FULL = 10,
    IRR_OP_REJECT_EXPIRED = 11,
    IRR_OP_REJECT_SUSPENDED = 12
} irr_operation_rejection_t;

/*
 * A request to admit an operation. `window_start/close` bound eligibility;
 * `expiry_us` bounds the request-idempotency retry window. No raw actuator
 * addresses: the arbiter resolves the zone binding from `zone_id`.
 */
typedef struct {
    irr_operation_trigger_t trigger;
    irr_zone_id_t zone_id;
    uint32_t expected_config_revision;
    uint64_t requested_volume_ul;   /* total dose, microlitres */
    irr_time_us window_start_us;    /* IRR_TIME_NEVER = no window start bound */
    irr_time_us window_close_us;    /* IRR_TIME_NEVER = no window close bound */
    irr_time_us expiry_us;          /* request retry/idempotency window */
    /* Optional owner-resolved local-civil eligibility bounds, epoch seconds.
     * Both zero means no calendar gate. These never replace monotonic limits;
     * current clock authority must validate them before hydraulic start. */
    int64_t civil_open_epoch_s;
    int64_t civil_close_epoch_s;
} irr_operation_request_t;

/*
 * The observed view of an operation. Timestamps use IRR_TIME_NEVER for "not
 * yet". Volumes are never substituted for one another: requested, reserved,
 * common-meter (measured), estimated-destination and uncertain are distinct.
 */
typedef struct {
    irr_operation_id_t id;
    irr_zone_id_t zone_id;
    irr_operation_trigger_t trigger;
    irr_operation_phase_t phase;
    irr_operation_outcome_t outcome;
    irr_operation_rejection_t rejection;
    irr_time_us accepted_us;
    irr_time_us started_us;
    irr_time_us finished_us;
    uint64_t requested_ul;
    uint64_t reserved_ul;
    uint64_t common_meter_ul;
    uint64_t estimated_destination_ul;
    uint64_t uncertain_ul;
    uint8_t isolation_quality;   /* 0 = none, 1 = electrical, 2 = hydraulic, 3 = mechanical */
    uint16_t queue_position;
    uint32_t effective_revision;
} irr_operation_view_t;

/* Advertised bounded capacities (shared contract; not authority for admission). */
#define IRR_OPERATION_QUEUE_CAPACITY 4u
#define IRR_OPERATION_HISTORY_VIEW_CAPACITY 16u

/* Isolation evidence quality levels. */
typedef enum {
    IRR_ISOLATION_NONE = 0,
    IRR_ISOLATION_ELECTRICAL = 1,
    IRR_ISOLATION_HYDRAULIC = 2,
    IRR_ISOLATION_MECHANICAL = 3
} irr_isolation_quality_t;

bool irr_operation_id_valid(irr_operation_id_t id);
bool irr_operation_trigger_valid(irr_operation_trigger_t t);
bool irr_operation_phase_valid(irr_operation_phase_t p);
bool irr_operation_outcome_valid(irr_operation_outcome_t o);
bool irr_operation_rejection_valid(irr_operation_rejection_t r);

/* True when the request references a valid zone and has a sane dose/window. */
bool irr_operation_request_valid(const irr_operation_request_t *r);

/* True when the view references a valid operation ID. */
bool irr_operation_view_valid(const irr_operation_view_t *v);

/*
 * Browser-safe 64-bit helpers: JavaScript numbers are exact only up to
 * 2^53 - 1, so larger IDs/counters/timestamps are serialized as decimal
 * strings. `irr_u64_fits_js_safe` reports whether the value can round-trip as
 * a JS number; `irr_u64_decimal` writes the decimal text (no NUL terminator)
 * and returns the number of digits written, or 0 when the buffer is too small.
 */
bool irr_u64_fits_js_safe(uint64_t v);
size_t irr_u64_decimal(uint64_t v, char *buf, size_t cap);

/* Target self-check: exercises the validators so --gc-sections retains them. */
int irr_operation_selfcheck(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_OPERATION_H */
