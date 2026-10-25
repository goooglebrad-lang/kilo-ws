# STM32G0 LL driver + CMSIS (vendored)

Minimal STM32G0 low-layer (LL) driver and CMSIS headers needed for a USART +
GPIO + RCC RS-485 driver. Downloaded raw from the official STMicroelectronics
and ARM repositories and committed for offline, reproducible builds.

## Sources

| Path | Upstream | License |
| --- | --- | --- |
| `Inc/core_cm0plus.h`, `Inc/cmsis_*.h`, `Inc/mpu_armv7.h` | [ARM-software/CMSIS_5](https://github.com/ARM-software/CMSIS_5) tag `5.9.0`, `CMSIS/Core/Include` | Apache-2.0 |
| `Inc/stm32g0xx.h`, `Inc/stm32g030xx.h`, `Inc/system_stm32g0xx.h`, `Src/system_stm32g0xx.c` | [STMicroelectronics/cmsis-device-g0](https://github.com/STMicroelectronics/cmsis-device-g0) `master` | BSD-3-Clause |
| `Inc/stm32g0xx_ll_*.h`, `Src/stm32g0xx_ll_*.c` (usart/gpio/rcc/bus/dma/pwr/utils/system/cortex) | [STMicroelectronics/stm32g0xx-hal-driver](https://github.com/STMicroelectronics/stm32g0xx-hal-driver) `master` | BSD-3-Clause |

## Notes

- The firmware defines `STM32G030xx` so `stm32g0xx.h` selects `stm32g030xx.h`.
- `stm32g0xx_ll_bus.h`, `stm32g0xx_ll_system.h`, `stm32g0xx_ll_cortex.h` are
  header-only (no `.c`).
- No HAL (`stm32g0xx_hal_*`) is vendored; the project uses LL only.
- Pin/instance selection (which USART, TX/RX pins, RS-485 DE pin) still requires
  board schematic confirmation — see `docs/blocked-features.md`.
