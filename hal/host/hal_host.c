/**
 * @file hal_host.c
 * @brief Host clock/timer implementation of the portable HAL (see hal_host.h).
 * @req SIM-T-009
 */

#include "hal/host/hal_host.h"

static irr_time_us g_now_us;                     /**< virtual monotonic now */
static uint32_t g_tick_interval_us = 1000u;      /**< 1 ms beat */

/**
 * @brief Set the virtual monotonic time returned by irr_hal_now_us().
 */
void irr_hal_host_set_now(irr_time_us now_us)
{
    g_now_us = now_us;
}

/**
 * @brief Set the beat interval reported by irr_hal_tick_interval_us().
 */
void irr_hal_host_set_tick_interval(uint32_t interval_us)
{
    if (interval_us != 0u) {
        g_tick_interval_us = interval_us;
    }
}

/**
 * @brief Return the virtual monotonic time.
 */
irr_time_us irr_hal_now_us(void)
{
    return g_now_us;
}

/**
 * @brief Return the configured application beat interval.
 */
uint32_t irr_hal_tick_interval_us(void)
{
    return g_tick_interval_us;
}
