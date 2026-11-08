/**
 * @file calibration.c
 * @brief Implementation of validated calibration setpoint edits (see calibration.h).
 *
 * @req WC-T-001
 * @req PC-T-002
 */

#include "shared/control/calibration.h"

/** @brief Initialise calibration to the documented defaults. */
void irr_calibration_init(irr_calibration_t *c)
{
    c->dry_permille = 300;
    c->wet_permille = 600;
    c->max_pressure_pa = 700000;
    c->dose_ul = 5000;
    c->revision = 0;
}

/** @brief Apply a range/order-checked setpoint edit and advance the revision. */
bool irr_calibration_set(irr_calibration_t *c, irr_cal_field_t field,
                         int64_t value)
{
    switch (field) {
    case IRR_CAL_DRY:
        if (value < 0 || value > 1000 || value >= c->wet_permille) {
            return false; /* range/order violation */
        }
        c->dry_permille = (int32_t)value;
        break;
    case IRR_CAL_WET:
        if (value < 0 || value > 1000 || value <= c->dry_permille) {
            return false;
        }
        c->wet_permille = (int32_t)value;
        break;
    case IRR_CAL_MAX_PRESSURE:
        if (value <= 0) {
            return false;
        }
        c->max_pressure_pa = (uint64_t)value;
        break;
    case IRR_CAL_DOSE:
        if (value <= 0) {
            return false; /* infeasible budget rejected (SC91) */
        }
        c->dose_ul = (uint64_t)value;
        break;
    default:
        return false;
    }
    c->revision++; /* committed + audited */
    return true;
}

/* Target self-check: a valid setpoint edit commits. */
int irr_calibration_selfcheck(void)
{
    irr_calibration_t c;
    irr_calibration_init(&c);
    return irr_calibration_set(&c, IRR_CAL_DRY, 250) ? 0 : 1;
}
