#ifndef IRR_HAL_INCLUDE_HAL_H
#define IRR_HAL_INCLUDE_HAL_H

/*
 * Portable HAL seam (S32): the few peripherals the CCU application touches.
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

/* Monotonic microsecond clock: sim time on host, SysTick/RTC on target. */
irr_time_us irr_hal_now_us(void);

/* Wall-clock interval between application beats, in microseconds. */
uint32_t irr_hal_tick_interval_us(void);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_INCLUDE_HAL_H */
