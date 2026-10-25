# S02 Blocked-Feature and Unsupported-Driver Register

S02 is a hard feasibility gate for the fixed parts. This register records what
could not be verified or implemented honestly, rather than fabricating success.

## BLOCKED: exact datasheet verification

| Item | Status | Evidence needed |
| --- | --- | --- |
| STM32G0 Flash/SRAM exact sizes | UNVERIFIED (planning values used) | ST product page timed out during review; vendor datasheet for G030F6/K6/K8 |
| RP2350 Flash/SRAM exact sizes | UNVERIFIED (provisional 520 KiB / 4 MiB) | Raspberry Pi product page returned HTTP 403 during review |
| Board pin/peripheral mappings | UNVERIFIED (see capability-matrix.md discrepancies) | Schematic confirmation of PC pressure (I2C vs ADC), LEVEL pins, M1..M6, VC alt pins, PSU timers, display interface |

## DEFERRED (not a failure of the fixed hardware)

| Item | Reason | Landed at |
| --- | --- | --- |
| CCU FreeRTOS + lwIP + Pico SDK | RP2350 needs Pico SDK boot stage 2 and TrustZone setup; the S02 skeleton is a non-FreeRTOS memory-region placeholder | CCU networking step (S02 item 4 compile-level prototype) |
| STM32 LL peripheral drivers | Skeletons use self-contained startup; portable controller cores compile but no LL GPIO/UART/I2C/TIM driver is wired to real pins | deferred to hardware bring-up |
| Real bootloader flash | Only a reserved 16 KiB region is allocated; recovery loader bring-up is a deployment gate | deferred per plan 7.2 |
| Tank fullness raw source (PC `LEVEL` sensor) | The WC `capacity_pct`/`capacity_ml`/`water_ml` are projected from `SimTopology.wc.tank_*_ml` (a modeling simplification); the raw source per `pc.md:15` is the PC `LEVEL` sensor over RS-485, and empty-tank is also derived from the flow-meter count (`pc.md:86`) | follow-up (D6 in `plans/wc-webui-implementation-plan.md`) |

## Unsupported-driver policy

No driver stub returns a fabricated success value. Drivers that are not yet
implemented either do not exist (feature not compiled) or return an explicit
error; there are no fake-passing HAL calls in the skeletons.

## Host toolchain note

The Arm GNU toolchain (gcc-arm-none-eabi 14.2.rel1) was installed to a
user-local prefix (`~/.local/arm-none-eabi-toolchain`) because `sudo` is not
available non-interactively. Its newlib standard headers are not auto-relocated,
so firmware builds add the relocated `usr/include/newlib` include path (see
cmake/toolchains/arm-none-eabi.cmake). A system `apt install gcc-arm-none-eabi`
produces the same binaries at `/usr` and is the preferred CI path.

## S17-S19 additions

| Item | Status | Note |
| --- | --- | --- |
| Playwright browser + mobile/keyboard acceptance | BLOCKED | Node.js absent in this environment; the `webui/` frontend now has a minimal Playwright project (`package.json`, `playwright.config.js`, `tests/acceptance.spec.js`) authored for SC59/SC60/SC79-SC84, but it cannot run without Node + `npx playwright install`. The gates fall back to the C integration suite (`test_wc_api.c`, `test_concurrent.c`) plus manual `file://` checks |
| 96 file-driven YAML scenario cases | COMPLETE (S21) | SC01-SC96 authored and passing (98 files; SC37/SC38 split PC/VC), plus SC097-SC099 end-to-end watering-loop cases |
| Target high-water-mark / interrupt-latency | DEFERRED | host FreeRTOS stack measurements do not replace target measurements; needs hardware bring-up |
| CCU lwIP + Pico SDK boot stage 2 | DEFERRED | `wc_ccu` remains a non-FreeRTOS memory placeholder; on-target HTTP/SSE binding lands at hardware bring-up |
| Host FreeRTOS `configUSE_TIMERS` | LIMITATION | V11.1.0 POSIX port hangs when the software-timer daemon starts first; host keeps `configUSE_TIMERS=0` and uses a software heartbeat monitor for stall detection |

## S31 RS-485 runtime note

The portable on-wire loop (`shared/comm/{stream_parser,node_runtime,master_runtime}.c`,
`hal/include/byte_link.h`, `hal/mcu/uart_byte_link.c`) now links into every
target image, and `pc`/`vc` `main.c` poll it through the `irr_uart_driver_t`
seam. The STM32G0 LL driver + CMSIS device/core headers are vendored
(`third_party/stm32g0/`), and a real polling USART driver
(`hal/mcu/stm32g0/uart_driver_stm32g0.c`) is pin-muxed from `input_documents/`
(PC: USART1 PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1). What remains is on-wire
hardware verification: the driver is unverified on silicon, runs on HSI16
(no PLL), and has no measured DE-turnaround timing.
