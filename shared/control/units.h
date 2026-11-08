#ifndef IRR_SHARED_CONTROL_UNITS_H
#define IRR_SHARED_CONTROL_UNITS_H

/**
 * @file units.h
 * @brief Fixed-width scaled-unit arithmetic and range validation.
 *
 * @req SYS-T-015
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

/** @brief Minimum representable power-of-ten scale exponent. */
#define IRR_SCALE_MIN (-18)
/** @brief Maximum representable power-of-ten scale exponent. */
#define IRR_SCALE_MAX (18)

/** @brief Result codes returned by the checked arithmetic helpers. */
typedef enum {
    IRR_UNITS_OK = 0,           /**< Operation succeeded. */
    IRR_UNITS_OVERFLOW = 1,     /**< Result not representable in int64_t. */
    IRR_UNITS_INVALID_ARG = 2,  /**< Scale/argument outside the valid range. */
    IRR_UNITS_DIVIDE_BY_ZERO = 3 /**< Division by zero. */
} irr_units_status_t;

/**
 * @brief A magnitude together with a power-of-ten scale.
 *
 * physical = value * 10^scale.
 */
typedef struct {
    int64_t value;  /**< Scaled magnitude. */
    int32_t scale;  /**< Power-of-ten exponent. */
} irr_scaled_t;

/**
 * @brief Checked 64-bit multiplication.
 *
 * @param a    Left factor.
 * @param b    Right factor.
 * @param out  Receives the product on success; unchanged on overflow.
 * @return     @ref IRR_UNITS_OK, or @ref IRR_UNITS_OVERFLOW when the product is
 *             not representable in int64_t.
 */
irr_units_status_t irr_mul_i64(int64_t a, int64_t b, int64_t *out);

/**
 * @brief Checked 64-bit division.
 *
 * @param a    Dividend.
 * @param b    Divisor.
 * @param out  Receives the quotient on success.
 * @return     @ref IRR_UNITS_DIVIDE_BY_ZERO for a zero divisor,
 *             @ref IRR_UNITS_OVERFLOW for INT64_MIN / -1, otherwise
 *             @ref IRR_UNITS_OK.
 */
irr_units_status_t irr_div_i64(int64_t a, int64_t b, int64_t *out);

/**
 * @brief Checked scaled multiplication.
 *
 * The result scale is the sum of the input scales.
 *
 * @param a    Left operand.
 * @param b    Right operand.
 * @param out  Receives the product on success.
 * @return     @ref IRR_UNITS_INVALID_ARG when the scale sum leaves the
 *             representable range, @ref IRR_UNITS_OVERFLOW when the magnitude
 *             product overflows, else @ref IRR_UNITS_OK.
 */
irr_units_status_t irr_scaled_mul(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out);

/**
 * @brief Checked scaled division.
 *
 * The result scale is the difference of the input scales.
 *
 * @param a    Dividend.
 * @param b    Divisor.
 * @param out  Receives the quotient on success.
 * @return     @ref IRR_UNITS_INVALID_ARG when the scale difference leaves the
 *             representable range, @ref IRR_UNITS_DIVIDE_BY_ZERO for a zero
 *             divisor, @ref IRR_UNITS_OVERFLOW for INT64_MIN / -1, else
 *             @ref IRR_UNITS_OK.
 */
irr_units_status_t irr_scaled_div(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out);

/**
 * @brief Saturating 64-bit addition.
 * @param a  First addend.
 * @param b  Second addend.
 * @return   a + b, clamped to INT64_MIN/INT64_MAX on overflow.
 */
int64_t irr_sat_add_i64(int64_t a, int64_t b);

/**
 * @brief Saturating 64-bit subtraction.
 * @param a  Minuend.
 * @param b  Subtrahend.
 * @return   a - b, clamped to INT64_MIN/INT64_MAX on overflow.
 */
int64_t irr_sat_sub_i64(int64_t a, int64_t b);

/**
 * @brief Inclusive range test.
 * @param value  Value to test.
 * @param lo     Inclusive lower bound.
 * @param hi     Inclusive upper bound (must be >= @p lo).
 * @return       true when @p lo <= @p value <= @p hi.
 */
bool irr_in_range_i64(int64_t value, int64_t lo, int64_t hi);

/**
 * @brief Clamp a value to an inclusive range.
 * @param value  Value to clamp.
 * @param lo     Inclusive lower bound.
 * @param hi     Inclusive upper bound (must be >= @p lo).
 * @return       @p value clamped to [@p lo, @p hi].
 */
int64_t irr_clamp_i64(int64_t value, int64_t lo, int64_t hi);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_UNITS_H */
