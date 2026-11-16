#ifndef IRR_SHARED_CONTROL_BUDGET_H
#define IRR_SHARED_CONTROL_BUDGET_H

/**
 * @file budget.h
 * @brief Bounded water-budget admission ledger (GP-12 component).
 *
 * @req WC-T-003
 *
 * This is a RAM ledger, not a durable admission authority. One owner must
 * journal changes atomically with admission/results before publishing them.
 * operation_store provides that single-writer durable projection; this module
 * alone grants no admission authority. Never persist these structs as raw bytes.
 *
 * All volumes are microlitres and all times are local monotonic microseconds.
 * The ledger has sixteen slots covering both live reservations and unexpired
 * terminal debits. An unknown water inventory fences admission until an
 * external audited recovery resolves it; tank reconciliation alone cannot
 * erase unknown rolling-cap consumption.
 */

#include "shared/control/operation.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Ledger slot count (live reservations plus unexpired terminal debits). */
#define IRR_BUDGET_SLOTS 16u
/** @brief Rolling-cap window in microseconds (24 hours). */
#define IRR_BUDGET_DAY_US INT64_C(86400000000)

/** @brief Admission/reconciliation result codes. */
typedef enum {
    IRR_BUDGET_OK = 0,        /**< Operation accepted. */
    IRR_BUDGET_ARGUMENT = -1, /**< Invalid argument. */
    IRR_BUDGET_TIME = -2,     /**< Monotonic time went backwards or is invalid. */
    IRR_BUDGET_UNKNOWN = -3,  /**< Water inventory unknown; admission fenced. */
    IRR_BUDGET_WATER = -4,    /**< Insufficient water for the request. */
    IRR_BUDGET_CAP = -5,      /**< Rolling-cap consumption exceeded. */
    IRR_BUDGET_INTERVAL = -6, /**< Minimum interval not yet elapsed. */
    IRR_BUDGET_FULL = -7,     /**< No free ledger slot. */
    IRR_BUDGET_STATE = -8     /**< Operation state does not allow the request. */
} irr_budget_status_t;

/** @brief One ledger entry: a live reservation or an unexpired terminal debit. */
typedef struct {
    irr_operation_id_t id;   /**< Operation identity. */
    irr_zone_id_t zone_id;   /**< Zone, or NONE for maintenance draws. */
    uint64_t reserved_ul;    /**< Volume reserved at admission. */
    uint64_t charged_ul;     /**< Conservative debit/exposure, not necessarily measured draw. */
    irr_time_us finished_us; /**< Monotonic time the entry became terminal. */
    bool dispatched;         /**< Dispatch intent was recorded. */
    bool terminal;           /**< No refund or second settlement is possible. */
} irr_budget_entry_t;

/** @brief Water-budget ledger state. */
typedef struct {
    uint64_t capacity_ul;          /**< Tank capacity. */
    uint64_t reserve_ul;           /**< Protected reserve never offered. */
    uint64_t available_ul;         /**< Currently available volume. */
    uint64_t lifetime_consumed_ul; /**< Conservative charge, not a measured total. */
    irr_operation_id_t high_water_id; /**< Highest rolling-window operation ID. */
    irr_time_us now_us;            /**< Last monotonic time observed. */
    bool tank_known;               /**< Inventory has been reconciled. */
    bool uncertain;                /**< An unknown settlement fenced admission. */
    irr_budget_entry_t entries[IRR_BUDGET_SLOTS]; /**< Fixed ledger slots. */
} irr_budget_t;

/**
 * @brief Initialise the ledger with unknown inventory.
 *
 * Initial inventory is unknown, never assumed full.
 *
 * @param b            Ledger to initialise.
 * @param capacity_ul  Tank capacity in microlitres.
 * @param reserve_ul   Protected reserve in microlitres.
 * @return             true on success; false on an invalid arrangement.
 */
bool irr_budget_init(irr_budget_t *b, uint64_t capacity_ul, uint64_t reserve_ul);

/**
 * @brief Reconcile the measured tank inventory.
 *
 * Explicit validated inventory/refill reconciliation; no live work is
 * permitted. Lifetime consumption and cap records are preserved.
 *
 * @param b        Ledger.
 * @param water_ul Measured water volume in microlitres.
 * @return         @ref IRR_BUDGET_OK on success, otherwise a status error.
 */
irr_budget_status_t irr_budget_reconcile_tank(irr_budget_t *b, uint64_t water_ul);

/**
 * @brief Advance the ledger clock and age out terminal entries.
 *
 * Advance only from monotonic elapsed time; UTC is deliberately not an input.
 * Terminal records expire after 24h; live reservations never expire here.
 *
 * @param b      Ledger.
 * @param now_us Current monotonic instant.
 * @return       @ref IRR_BUDGET_OK, or @ref IRR_BUDGET_TIME on a backwards jump.
 */
irr_budget_status_t irr_budget_advance(irr_budget_t *b, irr_time_us now_us);

/**
 * @brief Rebase the ledger after a validated external restore.
 *
 * After restoring through a validated external encoder, unknown downtime ages
 * nothing. All restrictions are retained for a fresh 24h from this boot instant.
 *
 * @param b      Ledger.
 * @param now_us Current monotonic instant.
 * @return       @ref IRR_BUDGET_OK, or a status error.
 */
irr_budget_status_t irr_budget_rebase(irr_budget_t *b, irr_time_us now_us);

/**
 * @brief Volume currently available for new admissions.
 * @param b  Ledger.
 * @return   Spendable volume in microlitres.
 */
uint64_t irr_budget_spendable(const irr_budget_t *b);

/**
 * @brief Reserve volume for an operation.
 *
 * IDs must increase, including after cancellation/expiry. Zone NONE is a
 * non-irrigation draw: tank accounting still applies, zone caps do not.
 * Irrigation requires a nonzero rolling cap; the interval is limited to 24h.
 * This core has no trigger bypass and never evicts an unexpired debit.
 *
 * @param b                   Ledger.
 * @param id                  Monotonic operation identity.
 * @param zone                Zone, or NONE for a non-irrigation draw.
 * @param volume_ul           Requested volume in microlitres.
 * @param rolling_cap_ul      Rolling 24h cap, or 0 for a non-irrigation draw.
 * @param minimum_interval_us Minimum time since the previous draw.
 * @return                    @ref IRR_BUDGET_OK on success, otherwise an error.
 */
irr_budget_status_t irr_budget_reserve(irr_budget_t *b, irr_operation_id_t id,
    irr_zone_id_t zone, uint64_t volume_ul, uint64_t rolling_cap_ul,
    irr_time_us minimum_interval_us);

/**
 * @brief Record dispatch intent for a reserved operation.
 * @param b   Ledger.
 * @param id  Operation identity.
 * @return    @ref IRR_BUDGET_OK on success, otherwise an error.
 */
irr_budget_status_t irr_budget_dispatch(irr_budget_t *b, irr_operation_id_t id);

/**
 * @brief Cancel a reservation and refund it in full.
 *
 * Full refund is allowed only before dispatch intent.
 *
 * @param b   Ledger.
 * @param id  Operation identity.
 * @return    @ref IRR_BUDGET_OK on success, otherwise an error.
 */
irr_budget_status_t irr_budget_cancel(irr_budget_t *b, irr_operation_id_t id);

/**
 * @brief Settle a dispatched operation with measured evidence.
 *
 * Final safe-isolation evidence is a caller prerequisite. The measured volume
 * plus additional bounded uncertainty is charged, even above the reservation.
 * Either UNKNOWN sentinel fences future admission; requested volume is never
 * evidence. Conservative reservation exposure may remain charged when actual
 * draw is unknown; lifetime_consumed_ul is not a measured-consumption total.
 * Preserve meter evidence separately. A second settlement is rejected
 * (including after the slot has aged out).
 *
 * @param b                        Ledger.
 * @param id                       Operation identity.
 * @param measured_ul              Measured volume in microlitres.
 * @param additional_uncertain_ul  Additional bounded uncertainty in microlitres.
 * @return                         @ref IRR_BUDGET_OK on success, otherwise an error.
 */
irr_budget_status_t irr_budget_settle(irr_budget_t *b, irr_operation_id_t id,
    uint64_t measured_ul, uint64_t additional_uncertain_ul);

#ifdef __cplusplus
}
#endif
#endif
