#ifndef IRR_SHARED_CONTROL_CALIBRATION_H
#define IRR_SHARED_CONTROL_CALIBRATION_H

/*
 * Calibration/setpoint edits (S14), shared C11 with explicit contexts.
 *
 * Setpoints are validated for range and order and, on a valid change, are
 * committed with a monotonic revision (audited). Infeasible budgets are
 * rejected.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_CAL_DRY = 0,
    IRR_CAL_WET = 1,
    IRR_CAL_MAX_PRESSURE = 2,
    IRR_CAL_DOSE = 3
} irr_cal_field_t;

typedef struct {
    int32_t dry_permille;
    int32_t wet_permille;
    uint64_t max_pressure_pa;
    uint64_t dose_ul;
    uint32_t revision;
} irr_calibration_t;

void irr_calibration_init(irr_calibration_t *c);

/* Apply a validated setpoint edit. Returns false when the value is out of
 * range/order (nothing committed). On success the revision increments. */
bool irr_calibration_set(irr_calibration_t *c, irr_cal_field_t field,
                         int64_t value);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_CALIBRATION_H */
