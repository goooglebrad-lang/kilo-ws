#ifndef IRR_SHARED_CONTROL_UNITS_H
#define IRR_SHARED_CONTROL_UNITS_H

/*
 * Fixed-width scaled-unit arithmetic and range validation.
 *
 * The irrigation controllers exchange physical quantities as fixed-width
 * integers with an explicit power-of-ten scale. For example a volume of
 * 50 microlitres is represented as value=50 with scale=0 when the documented
 * unit is microlitres, or value=50 with scale=-6 when the base unit is litres.
 * The unit itself is documented at each call site; this module only carries
 * the numeric magnitude and scale.
 *
 * All intermediate arithmetic is 64-bit and checked for overflow so that a
 * wrapped result cannot silently corrupt a dose, pressure or time budget.
 * These functions have no platform or OS dependency and are safe to use on the
 * Cortex-M0+ targets as well as the host.
 */

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bounds on the power-of-ten scale exponent. */
#define IRR_SCALE_MIN (-18)
#define IRR_SCALE_MAX (18)

/* Result codes returned by the checked arithmetic helpers. */
typedef enum {
    IRR_UNITS_OK = 0,
    IRR_UNITS_OVERFLOW = 1,
    IRR_UNITS_INVALID_ARG = 2,
    IRR_UNITS_DIVIDE_BY_ZERO = 3
} irr_units_status_t;

/* A magnitude together with a power-of-ten scale: physical = value * 10^scale. */
typedef struct {
    int64_t value;
    int32_t scale;
} irr_scaled_t;

/*
 * Checked 64-bit multiplication. Writes the product to *out and returns
 * IRR_UNITS_OK, or IRR_UNITS_OVERFLOW when the product is not representable in
 * int64_t (leaving *out unchanged).
 */
irr_units_status_t irr_mul_i64(int64_t a, int64_t b, int64_t *out);

/*
 * Checked 64-bit division. Returns IRR_UNITS_DIVIDE_BY_ZERO for a zero
 * divisor, IRR_UNITS_OVERFLOW for INT64_MIN / -1, otherwise IRR_UNITS_OK.
 */
irr_units_status_t irr_div_i64(int64_t a, int64_t b, int64_t *out);

/*
 * Checked scaled multiplication. The result scale is the sum of the input
 * scales. Returns IRR_UNITS_INVALID_ARG when that sum leaves the representable
 * range, IRR_UNITS_OVERFLOW when the magnitude product overflows, else
 * IRR_UNITS_OK.
 */
irr_units_status_t irr_scaled_mul(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out);

/*
 * Checked scaled division. The result scale is the difference of the input
 * scales. Returns IRR_UNITS_INVALID_ARG when that difference leaves the
 * representable range, IRR_UNITS_DIVIDE_BY_ZERO for a zero divisor,
 * IRR_UNITS_OVERFLOW for INT64_MIN / -1, else IRR_UNITS_OK.
 */
irr_units_status_t irr_scaled_div(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out);

/* Saturating 64-bit addition: clamps to INT64_MIN/INT64_MAX on overflow. */
int64_t irr_sat_add_i64(int64_t a, int64_t b);

/* Saturating 64-bit subtraction: clamps to INT64_MIN/INT64_MAX on overflow. */
int64_t irr_sat_sub_i64(int64_t a, int64_t b);

/* Inclusive range test. lo must be <= hi. */
bool irr_in_range_i64(int64_t value, int64_t lo, int64_t hi);

/* Clamp value to the inclusive range [lo, hi]. lo must be <= hi. */
int64_t irr_clamp_i64(int64_t value, int64_t lo, int64_t hi);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_UNITS_H */
