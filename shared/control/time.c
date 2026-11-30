/**
 * @file time.c
 * @brief Implementation of the two-clock time contract (see time.h).
 *
 * @req SYS-T-016
 */

#include "shared/control/time.h"

#include "shared/control/units.h"

irr_time_us irr_time_tick_ms(irr_tick_clock_t *clock, uint32_t tick)
{
    uint32_t delta = tick - clock->previous_tick;
    clock->previous_tick = tick;
    clock->elapsed_us = irr_time_add_us(clock->elapsed_us, (int64_t)delta * 1000);
    return clock->elapsed_us;
}

/**
 * @brief Saturating monotonic addition.
 */
irr_time_us irr_time_add_us(irr_time_us base, int64_t delta_us)
{
    return irr_sat_add_i64(base, delta_us);
}

/**
 * @brief Non-negative saturating duration between two instants.
 */
irr_time_us irr_time_between(irr_time_us start, irr_time_us end)
{
    if (end <= start) {
        return 0;
    }
    return irr_sat_sub_i64(end, start);
}

/**
 * @brief Compare two monotonic instants.
 */
int irr_time_compare(irr_time_us a, irr_time_us b)
{
    if (a < b) {
        return -1;
    }
    if (a > b) {
        return 1;
    }
    return 0;
}

/**
 * @brief Test whether a deadline has been reached.
 */
bool irr_time_is_due(irr_time_us deadline, irr_time_us now)
{
    return deadline <= now;
}
