#ifndef IRR_HAL_INCLUDE_HAL_H
#define IRR_HAL_INCLUDE_HAL_H

/**
 * @file hal.h
 * @brief Portable HAL seam (S32): the few peripherals the CCU application
 *        touches.
 *
 * @req SIM-T-009
 *
 * Host implementations live under `hal/host/` (sim time, POSIX timer, file
 * storage, loopback HTTP); target implementations are the STM32/RP2350 drivers
 * (or their honest stubs). This keeps the CCU application source identical on
 * host and target.
 */

#include <stdint.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Monotonic microsecond clock.
 *
 * Sim time on host, SysTick/RTC on target.
 *
 * @return Current @ref irr_time_us monotonic instant.
 */
irr_time_us irr_hal_now_us(void);

/**
 * @brief Wall-clock interval between application beats.
 *
 * @return Beat interval in microseconds.
 */
uint32_t irr_hal_tick_interval_us(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_INCLUDE_HAL_H */
