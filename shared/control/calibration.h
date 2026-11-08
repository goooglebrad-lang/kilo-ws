#ifndef IRR_SHARED_CONTROL_CALIBRATION_H
#define IRR_SHARED_CONTROL_CALIBRATION_H

/**
 * @file calibration.h
 * @brief Calibration/setpoint edits (S14), shared C11 with explicit contexts.
 *
 * @req WC-T-001
 * @req PC-T-002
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

/** @brief Editable calibration setpoints. */
typedef enum {
    IRR_CAL_DRY = 0,          /**< Dry soil threshold (per mille). */
    IRR_CAL_WET = 1,          /**< Wet soil threshold (per mille). */
    IRR_CAL_MAX_PRESSURE = 2, /**< Maximum allowed pressure (pascals). */
    IRR_CAL_DOSE = 3          /**< Default dose (microlitres). */
} irr_cal_field_t;

/** @brief Committed calibration setpoints and their revision. */
typedef struct {
    int32_t dry_permille;   /**< Dry threshold, per mille. */
    int32_t wet_permille;   /**< Wet threshold, per mille. */
    uint64_t max_pressure_pa; /**< Maximum pressure in pascals. */
    uint64_t dose_ul;       /**< Default dose in microlitres. */
    uint32_t revision;      /**< Monotonic revision of the last accepted edit. */
} irr_calibration_t;

/**
 * @brief Initialise calibration to the documented defaults.
 * @param c  Calibration state.
 */
void irr_calibration_init(irr_calibration_t *c);

/**
 * @brief Apply a validated setpoint edit.
 *
 * Returns false when the value is out of range/order (nothing committed). On
 * success the revision increments.
 *
 * @param c      Calibration state.
 * @param field  Field to edit.
 * @param value  New value in the field's documented units.
 * @return       true when the edit was committed.
 */
bool irr_calibration_set(irr_calibration_t *c, irr_cal_field_t field,
                         int64_t value);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_CALIBRATION_H */
