#ifndef IRR_SHARED_CONTROL_BUDGET_H
#define IRR_SHARED_CONTROL_BUDGET_H

#include "shared/control/operation.h"

#ifdef __cplusplus
extern "C" {
#endif

/* GP-12 component, not a durable admission authority. One owner must journal
 * changes atomically with admission/results before publishing them. No product
 * runtime uses this RAM ledger yet. Never persist these structs as raw bytes.
 * All volumes are microlitres, all times are local monotonic microseconds.
 * Sixteen slots include both live reservations and unexpired terminal debits.
 * Unknown water fences admission until an external audited recovery resolves it;
 * tank reconciliation alone cannot erase unknown rolling-cap consumption. */
#define IRR_BUDGET_SLOTS 16u
#define IRR_BUDGET_DAY_US INT64_C(86400000000)

typedef enum {
    IRR_BUDGET_OK = 0,
    IRR_BUDGET_ARGUMENT = -1,
    IRR_BUDGET_TIME = -2,
    IRR_BUDGET_UNKNOWN = -3,
    IRR_BUDGET_WATER = -4,
    IRR_BUDGET_CAP = -5,
    IRR_BUDGET_INTERVAL = -6,
    IRR_BUDGET_FULL = -7,
    IRR_BUDGET_STATE = -8
} irr_budget_status_t;

typedef struct {
    irr_operation_id_t id;
    irr_zone_id_t zone_id; /* NONE for maintenance, never plant attribution */
    uint64_t reserved_ul;
    uint64_t charged_ul;
    irr_time_us finished_us;
    bool dispatched;
    bool terminal;
} irr_budget_entry_t;

typedef struct {
    uint64_t capacity_ul;
    uint64_t reserve_ul;
    uint64_t available_ul;
    uint64_t lifetime_consumed_ul; /* conservative charge, not a measured total */
    irr_operation_id_t high_water_id;
    irr_time_us now_us;
    bool tank_known;
    bool uncertain;
    irr_budget_entry_t entries[IRR_BUDGET_SLOTS];
} irr_budget_t;

/* Initial inventory is unknown, never assumed full. */
bool irr_budget_init(irr_budget_t *b, uint64_t capacity_ul, uint64_t reserve_ul);
/* Explicit validated inventory/re-fill reconciliation; no live work permitted.
 * Lifetime consumption and cap records are preserved. */
irr_budget_status_t irr_budget_reconcile_tank(irr_budget_t *b, uint64_t water_ul);
/* Advance only from monotonic elapsed time; UTC is deliberately not an input.
 * Terminal records expire after 24h; live reservations never expire here. */
irr_budget_status_t irr_budget_advance(irr_budget_t *b, irr_time_us now_us);
/* After restoring through a validated external encoder, unknown downtime ages
 * nothing. Retain all restrictions for a fresh 24h from this boot instant. */
irr_budget_status_t irr_budget_rebase(irr_budget_t *b, irr_time_us now_us);
uint64_t irr_budget_spendable(const irr_budget_t *b);
/* IDs must increase, including after cancellation/expiry. zone NONE is a
 * non-irrigation draw: tank accounting still applies, zone caps do not.
 * Irrigation requires a nonzero rolling cap; interval is limited to 24h.
 * This core has no trigger bypass and never evicts an unexpired debit. */
irr_budget_status_t irr_budget_reserve(irr_budget_t *b, irr_operation_id_t id,
    irr_zone_id_t zone, uint64_t volume_ul, uint64_t rolling_cap_ul,
    irr_time_us minimum_interval_us);
irr_budget_status_t irr_budget_dispatch(irr_budget_t *b, irr_operation_id_t id);
/* Full refund is allowed only before dispatch intent. */
irr_budget_status_t irr_budget_cancel(irr_budget_t *b, irr_operation_id_t id);
/* Final safe-isolation evidence is a caller prerequisite. Measured volume plus
 * additional bounded uncertainty is charged, even above the reservation. Either
 * UNKNOWN sentinel fences future admission; requested volume is never evidence.
 * A second settlement is rejected (including after the slot has aged out). */
irr_budget_status_t irr_budget_settle(irr_budget_t *b, irr_operation_id_t id,
    uint64_t measured_ul, uint64_t additional_uncertain_ul);

#ifdef __cplusplus
}
#endif
#endif
