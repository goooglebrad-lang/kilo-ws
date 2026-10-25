#ifndef IRR_HAL_HOST_HAL_HOST_H
#define IRR_HAL_HOST_HAL_HOST_H

/*
 * Host clock/timer implementation of `hal/include/hal.h` (S32): a settable
 * virtual now (the sim time source) and a configurable beat interval, so the
 * CCU application runs on host time instead of the MCU SysTick/RTC.
 */

#include "hal/include/hal.h"

#ifdef __cplusplus
extern "C" {
#endif

void irr_hal_host_set_now(irr_time_us now_us);
void irr_hal_host_set_tick_interval(uint32_t interval_us);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_HAL_HOST_H */
