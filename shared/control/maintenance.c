/**
 * @file maintenance.c
 * @brief Implementation of the maintenance workflow (see maintenance.h).
 *
 * @req PC-F-003
 * @req WC-F-006
 */

#include "shared/control/maintenance.h"

#include <string.h>

/**
 * @brief Saturating unsigned 64-bit addition.
 * @param a  First operand.
 * @param b  Second operand.
 * @return   Sum, clamped to UINT64_MAX.
 */
static uint64_t u64_sat_add(uint64_t a, uint64_t b)
{
    if (UINT64_MAX - a < b) {
        return UINT64_MAX;
    }
    return a + b;
}

/** @brief Initialise maintenance state with a full tank. */
void irr_maint_init(irr_maintenance_t *m, uint64_t capacity_ul)
{
    memset(m, 0, sizeof(*m));
    m->capacity_ul = capacity_ul;
    m->available_ul = capacity_ul; /* starts full */
}

/** @brief Begin a bounded fill/blow-out; rejects conflicts and bad limits. */
bool irr_maint_begin(irr_maintenance_t *m, irr_maint_op_t op, uint64_t limit_ul)
{
    if (m->op != IRR_MAINT_OP_NONE) {
        return false; /* already active: no maintenance conflict */
    }
    if (op == IRR_MAINT_OP_NONE || limit_ul == 0u) {
        return false;
    }
    m->op = op;
    m->op_applied_ul = 0;
    m->op_limit_ul = limit_ul;
    return true;
}

/** @brief Apply bounded volume to the active operation. */
bool irr_maint_apply(irr_maintenance_t *m, uint64_t volume_ul)
{
    if (m->op == IRR_MAINT_OP_NONE) {
        return false;
    }
    if (m->op_applied_ul >= m->op_limit_ul) {
        return false; /* bounded: limit reached */
    }
    uint64_t remaining = m->op_limit_ul - m->op_applied_ul;
    uint64_t taken = (volume_ul < remaining) ? volume_ul : remaining;
    m->op_applied_ul = u64_sat_add(m->op_applied_ul, taken);

    if (m->op == IRR_MAINT_OP_FILL) {
        /* Fill reconciles available + commissioning volume; never dose
         * accounting. */
        uint64_t space = m->capacity_ul - m->available_ul;
        uint64_t added = (taken < space) ? taken : space;
        m->available_ul = u64_sat_add(m->available_ul, added);
        m->commissioned_ul = u64_sat_add(m->commissioned_ul, added);
    }
    /* Blow-out: bounded, no volume accounting. */
    return true;
}

/** @brief End the active maintenance operation and clear its bounds. */
void irr_maint_end(irr_maintenance_t *m)
{
    m->op = IRR_MAINT_OP_NONE;
    m->op_applied_ul = 0;
    m->op_limit_ul = 0;
}

/** @brief Reconcile a refill and clear the empty-tank fault above 5% capacity. */
bool irr_tank_refill(irr_maintenance_t *m, uint64_t refill_ul)
{
    uint64_t space = m->capacity_ul - m->available_ul;
    uint64_t added = (refill_ul < space) ? refill_ul : space;
    m->available_ul = u64_sat_add(m->available_ul, added);

    /* Preflight: clear the empty-tank fault when a valid level is present. */
    if (m->available_ul > m->capacity_ul / 20u) { /* > 5 % */
        m->empty_tank_fault = false;
    }
    /* Cumulative consumption is preserved (never reset by a refill). */
    return true;
}

/** @brief Reset selected service counters; lifetime volume is always retained. */
void irr_maint_reset_counters(irr_maintenance_t *m, bool reset_cycles,
                              bool reset_runtime)
{
    if (reset_cycles) {
        m->counters.pump_cycles = 0;
        m->counters.valve_cycles = 0;
    }
    if (reset_runtime) {
        m->counters.pump_runtime_s = 0;
    }
    /* lifetime_volume_ul is retained. */
}

/** @brief Enter ready-for-power-off only after both stop and flush completed. */
bool irr_maint_ready_poweroff(irr_maintenance_t *m, bool stop_done,
                              bool flush_done)
{
    m->stop_done = stop_done;
    m->flush_done = flush_done;
    m->ready_for_power_off = stop_done && flush_done;
    return m->ready_for_power_off;
}

/** @brief Record consumed water, updating cumulative and available volume. */
void irr_maint_record_consumption(irr_maintenance_t *m, uint64_t volume_ul)
{
    m->lifetime_consumed_ul = u64_sat_add(m->lifetime_consumed_ul, volume_ul);
    m->counters.lifetime_volume_ul = m->lifetime_consumed_ul;
    if (m->available_ul >= volume_ul) {
        m->available_ul -= volume_ul;
    } else {
        m->available_ul = 0;
    }
}

/* Target self-check: a bounded fill then ready-for-power-off. */
int irr_maintenance_selfcheck(void)
{
    irr_maintenance_t m;
    irr_maint_init(&m, 100000);
    m.available_ul = 0;
    if (!irr_maint_begin(&m, IRR_MAINT_OP_FILL, 1000)) {
        return 1;
    }
    if (!irr_maint_apply(&m, 500)) {
        return 1;
    }
    irr_maint_end(&m);
    return irr_maint_ready_poweroff(&m, true, true) ? 0 : 1;
}
