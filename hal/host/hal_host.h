#ifndef IRR_HAL_HOST_HAL_HOST_H
#define IRR_HAL_HOST_HAL_HOST_H

/**
 * @file hal_host.h
 * @brief Host clock/timer implementation of `hal/include/hal.h` (S32).
 *
 * @req SIM-T-009
 *
 * Provides a settable virtual now (the sim time source) and a configurable beat
 * interval, so the CCU application runs on host time instead of the MCU
 * SysTick/RTC.
 */

#include "hal/include/hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Set the virtual monotonic time returned by irr_hal_now_us().
 *
 * @param now_us  New monotonic instant in microseconds.
 */
void irr_hal_host_set_now(irr_time_us now_us);

/**
 * @brief Set the application beat interval reported by
 *        irr_hal_tick_interval_us().
 *
 * @param interval_us  Interval in microseconds; 0 is ignored and keeps the
 *                     current interval.
 */
void irr_hal_host_set_tick_interval(uint32_t interval_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_HAL_HOST_H */
