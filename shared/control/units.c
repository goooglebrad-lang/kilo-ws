/**
 * @file units.c
 * @brief Implementation of checked scaled-unit arithmetic (see units.h).
 *
 * @req SYS-T-015
 */

#include "shared/control/units.h"

#include <stddef.h>

/** @brief Checked signed 64-bit multiplication. */
irr_units_status_t irr_mul_i64(int64_t a, int64_t b, int64_t *out)
{
    if (out == NULL) {
        return IRR_UNITS_INVALID_ARG;
    }
    if (a > 0) {
        if (b > 0) {
            if (a > INT64_MAX / b) {
                return IRR_UNITS_OVERFLOW;
            }
        } else {
            if (b < INT64_MIN / a) {
                return IRR_UNITS_OVERFLOW;
            }
        }
    } else {
        if (b > 0) {
            if (a < INT64_MIN / b) {
                return IRR_UNITS_OVERFLOW;
            }
        } else if (a != 0 && b < INT64_MAX / a) {
            return IRR_UNITS_OVERFLOW;
        }
    }
    *out = a * b;
    return IRR_UNITS_OK;
}

/** @brief Checked signed 64-bit division (rejects /0 and INT64_MIN / -1). */
irr_units_status_t irr_div_i64(int64_t a, int64_t b, int64_t *out)
{
    if (out == NULL) {
        return IRR_UNITS_INVALID_ARG;
    }
    if (b == 0) {
        return IRR_UNITS_DIVIDE_BY_ZERO;
    }
    if (a == INT64_MIN && b == -1) {
        return IRR_UNITS_OVERFLOW;
    }
    *out = a / b;
    return IRR_UNITS_OK;
}

/** @brief Multiply two scaled values, adding their scales. */
irr_units_status_t irr_scaled_mul(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out)
{
    if (out == NULL) {
        return IRR_UNITS_INVALID_ARG;
    }
    if (a.scale < IRR_SCALE_MIN || a.scale > IRR_SCALE_MAX ||
        b.scale < IRR_SCALE_MIN || b.scale > IRR_SCALE_MAX) {
        return IRR_UNITS_INVALID_ARG;
    }
    int64_t sum = (int64_t)a.scale + (int64_t)b.scale;
    if (sum < IRR_SCALE_MIN || sum > IRR_SCALE_MAX) {
        return IRR_UNITS_INVALID_ARG;
    }
    int64_t value = 0;
    irr_units_status_t status = irr_mul_i64(a.value, b.value, &value);
    if (status != IRR_UNITS_OK) {
        return status;
    }
    out->value = value;
    out->scale = (int32_t)sum;
    return IRR_UNITS_OK;
}

/** @brief Divide two scaled values, subtracting their scales. */
irr_units_status_t irr_scaled_div(irr_scaled_t a, irr_scaled_t b, irr_scaled_t *out)
{
    if (out == NULL) {
        return IRR_UNITS_INVALID_ARG;
    }
    if (a.scale < IRR_SCALE_MIN || a.scale > IRR_SCALE_MAX ||
        b.scale < IRR_SCALE_MIN || b.scale > IRR_SCALE_MAX) {
        return IRR_UNITS_INVALID_ARG;
    }
    int64_t diff = (int64_t)a.scale - (int64_t)b.scale;
    if (diff < IRR_SCALE_MIN || diff > IRR_SCALE_MAX) {
        return IRR_UNITS_INVALID_ARG;
    }
    int64_t value = 0;
    irr_units_status_t status = irr_div_i64(a.value, b.value, &value);
    if (status != IRR_UNITS_OK) {
        return status;
    }
    out->value = value;
    out->scale = (int32_t)diff;
    return IRR_UNITS_OK;
}

/** @brief Saturating signed 64-bit addition. */
int64_t irr_sat_add_i64(int64_t a, int64_t b)
{
    if (b > 0 && a > INT64_MAX - b) {
        return INT64_MAX;
    }
    if (b < 0 && a < INT64_MIN - b) {
        return INT64_MIN;
    }
    return a + b;
}

/** @brief Saturating signed 64-bit subtraction. */
int64_t irr_sat_sub_i64(int64_t a, int64_t b)
{
    if (b < 0 && a > INT64_MAX + b) {
        return INT64_MAX;
    }
    if (b > 0 && a < INT64_MIN + b) {
        return INT64_MIN;
    }
    return a - b;
}

/** @brief Test whether a value lies in an inclusive range. */
bool irr_in_range_i64(int64_t value, int64_t lo, int64_t hi)
{
    if (lo > hi) {
        return false;
    }
    return value >= lo && value <= hi;
}

/** @brief Clamp a value into an inclusive range (invalid range returns lo). */
int64_t irr_clamp_i64(int64_t value, int64_t lo, int64_t hi)
{
    if (lo > hi) {
        return lo;
    }
    if (value < lo) {
        return lo;
    }
    if (value > hi) {
        return hi;
    }
    return value;
}
