/**
 * @file budget.c
 * @brief Implementation of the bounded water-budget admission ledger (see budget.h).
 *
 * @req WC-T-003
 */

#include "shared/control/budget.h"

#include <string.h>

/**
 * @brief Find the ledger entry for an operation ID.
 * @param b   Ledger.
 * @param id  Operation ID.
 * @return    Entry pointer, or NULL when absent/invalid.
 */
static irr_budget_entry_t *find_entry(irr_budget_t *b, irr_operation_id_t id)
{
    if (b == NULL || id == 0u) return NULL;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
        if (b->entries[i].id == id) return &b->entries[i];
    return NULL;
}

/** @brief Initialise the ledger with unknown inventory. */
bool irr_budget_init(irr_budget_t *b, uint64_t capacity_ul, uint64_t reserve_ul)
{
    if (b == NULL || capacity_ul == 0u || capacity_ul == UINT64_MAX ||
        reserve_ul > capacity_ul) return false;
    memset(b, 0, sizeof(*b));
    b->capacity_ul = capacity_ul;
    b->reserve_ul = reserve_ul;
    return true;
}

/** @brief Reconcile measured tank inventory; refuses while work is live. */
irr_budget_status_t irr_budget_reconcile_tank(irr_budget_t *b, uint64_t water_ul)
{
    if (b == NULL || water_ul > b->capacity_ul) return IRR_BUDGET_ARGUMENT;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
        if (b->entries[i].id != 0u && !b->entries[i].terminal)
            return IRR_BUDGET_STATE;
    b->available_ul = water_ul;
    b->tank_known = true;
    return IRR_BUDGET_OK;
}

/** @brief Advance monotonic time and age out terminal entries. */
irr_budget_status_t irr_budget_advance(irr_budget_t *b, irr_time_us now_us)
{
    if (b == NULL) return IRR_BUDGET_ARGUMENT;
    if (now_us < 0 || now_us == IRR_TIME_NEVER || now_us < b->now_us)
        return IRR_BUDGET_TIME;
    b->now_us = now_us;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
        irr_budget_entry_t *e = &b->entries[i];
        if (e->id != 0u && e->terminal &&
            now_us - e->finished_us >= IRR_BUDGET_DAY_US)
            memset(e, 0, sizeof(*e));
    }
    return IRR_BUDGET_OK;
}

/** @brief Rebase terminal timestamps after a validated external restore. */
irr_budget_status_t irr_budget_rebase(irr_budget_t *b, irr_time_us now_us)
{
    if (b == NULL) return IRR_BUDGET_ARGUMENT;
    if (now_us < 0 || now_us == IRR_TIME_NEVER) return IRR_BUDGET_TIME;
    b->now_us = now_us;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
        if (b->entries[i].id != 0u && b->entries[i].terminal)
            b->entries[i].finished_us = now_us;
    return IRR_BUDGET_OK;
}

/** @brief Volume available for new admissions (reserve and live work deducted). */
uint64_t irr_budget_spendable(const irr_budget_t *b)
{
    if (b == NULL || !b->tank_known || b->uncertain ||
        b->available_ul <= b->reserve_ul) return 0u;
    uint64_t left = b->available_ul - b->reserve_ul;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
        const irr_budget_entry_t *e = &b->entries[i];
        if (e->id == 0u || e->terminal) continue;
        if (e->reserved_ul >= left) return 0u;
        left -= e->reserved_ul;
    }
    return left;
}

/** @brief Reserve volume for an operation within water, cap and interval limits. */
irr_budget_status_t irr_budget_reserve(irr_budget_t *b, irr_operation_id_t id,
    irr_zone_id_t zone, uint64_t volume_ul, uint64_t rolling_cap_ul,
    irr_time_us minimum_interval_us)
{
    if (b == NULL || id == 0u || volume_ul == 0u || volume_ul == UINT64_MAX ||
        minimum_interval_us < 0 || minimum_interval_us > IRR_BUDGET_DAY_US ||
        (zone != IRR_ZONE_ID_NONE &&
         (rolling_cap_ul == 0u || rolling_cap_ul == UINT64_MAX)))
        return IRR_BUDGET_ARGUMENT;
    if (id <= b->high_water_id) return IRR_BUDGET_STATE;
    if (!b->tank_known || b->uncertain) return IRR_BUDGET_UNKNOWN;
    if (volume_ul > irr_budget_spendable(b)) return IRR_BUDGET_WATER;
    uint64_t allowance = rolling_cap_ul;
    irr_budget_entry_t *slot = NULL;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i) {
        irr_budget_entry_t *e = &b->entries[i];
        if (e->id == 0u) { slot = e; continue; }
        if (zone == IRR_ZONE_ID_NONE || e->zone_id != zone) continue;
        if (minimum_interval_us != 0 && (!e->terminal ||
            b->now_us - e->finished_us < minimum_interval_us))
            return IRR_BUDGET_INTERVAL;
        uint64_t debit = e->terminal ? e->charged_ul : e->reserved_ul;
        if (debit > allowance) return IRR_BUDGET_CAP;
        allowance -= debit;
    }
    if (zone != IRR_ZONE_ID_NONE && volume_ul > allowance)
        return IRR_BUDGET_CAP;
    if (slot == NULL) return IRR_BUDGET_FULL;
    *slot = (irr_budget_entry_t){.id = id, .zone_id = zone,
                               .reserved_ul = volume_ul};
    b->high_water_id = id;
    return IRR_BUDGET_OK;
}

/** @brief Record dispatch intent for a reserved operation. */
irr_budget_status_t irr_budget_dispatch(irr_budget_t *b, irr_operation_id_t id)
{
    irr_budget_entry_t *e = find_entry(b, id);
    if (e == NULL || e->terminal) return IRR_BUDGET_STATE;
    e->dispatched = true;
    return IRR_BUDGET_OK;
}

/** @brief Cancel and fully refund a reservation made before dispatch intent. */
irr_budget_status_t irr_budget_cancel(irr_budget_t *b, irr_operation_id_t id)
{
    irr_budget_entry_t *e = find_entry(b, id);
    if (e == NULL || e->terminal || e->dispatched) return IRR_BUDGET_STATE;
    memset(e, 0, sizeof(*e));
    return IRR_BUDGET_OK;
}

/** @brief Settle a dispatched operation with measured volume plus uncertainty. */
irr_budget_status_t irr_budget_settle(irr_budget_t *b, irr_operation_id_t id,
    uint64_t measured_ul, uint64_t additional_uncertain_ul)
{
    irr_budget_entry_t *e = find_entry(b, id);
    if (e == NULL || e->terminal || !e->dispatched) return IRR_BUDGET_STATE;
    bool unknown = measured_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
        additional_uncertain_ul == IRR_OPERATION_VOLUME_UNKNOWN;
    uint64_t charge;
    if (!unknown && measured_ul >= UINT64_MAX - additional_uncertain_ul) {
        charge = UINT64_MAX;
        unknown = true;
    } else {
        charge = unknown ? e->reserved_ul : measured_ul + additional_uncertain_ul;
    }
    /* A known partial measurement remains a lower bound even when its
     * additional uncertainty is unknown. Never clamp excess to the request. */
    if (unknown && measured_ul != IRR_OPERATION_VOLUME_UNKNOWN && measured_ul > charge)
        charge = measured_ul;
    if (unknown && additional_uncertain_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
        additional_uncertain_ul > charge)
        charge = additional_uncertain_ul;
    e->charged_ul = charge;
    e->finished_us = b->now_us;
    e->terminal = true;
    b->available_ul = charge >= b->available_ul ? 0u : b->available_ul - charge;
    if (charge > UINT64_MAX - b->lifetime_consumed_ul) {
        b->lifetime_consumed_ul = UINT64_MAX;
        unknown = true;
    } else {
        b->lifetime_consumed_ul += charge;
    }
    if (unknown) {
        b->uncertain = true;
        b->tank_known = false;
    }
    return IRR_BUDGET_OK;
}
