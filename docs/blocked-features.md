# S02 Blocked-Feature and Unsupported-Driver Register

S02 is a hard feasibility gate for the fixed parts. This register records what
could not be verified or implemented honestly, rather than fabricating success.

## BLOCKED: exact datasheet verification

| Item | Status | Evidence needed |
| --- | --- | --- |
| STM32G0 Flash/SRAM exact sizes (SYS-T-017) | UNVERIFIED (planning values used) | ST product page timed out during review; vendor datasheet for G030F6/K6/K8 |
| RP2350 Flash/SRAM exact sizes (SYS-T-017) | UNVERIFIED (provisional 520 KiB / 4 MiB) | Raspberry Pi product page returned HTTP 403 during review |
| Board pin/peripheral mappings (SYS-T-001) | UNVERIFIED (see capability-matrix.md discrepancies) | Schematic confirmation of PC pressure (I2C vs ADC), LEVEL pins, M1..M6, VC alt pins, PSU timers, display interface |

## DEFERRED (not a failure of the fixed hardware)

| Item | Reason | Landed at |
| --- | --- | --- |
| CCU FreeRTOS + lwIP + Pico SDK (SYS-T-014) | Pico SDK/cyw43/lwIP and FreeRTOS now link in `wc_ccu`; WiFi credentials and on-silicon verification remain open | partial (S39) |
| STM32 LL peripheral drivers (COM-T-004) | `pc`/`vc` link the real polling USART1 driver; GPIO/I2C/TIM/ADC drivers remain hardware bring-up | partially resolved (S39) |
| Real bootloader flash (FLS-T-004) | Only a reserved 16 KiB region is allocated; recovery loader bring-up is a deployment gate | deferred per plan 7.2 |
| Tank fullness raw source (PC `LEVEL` sensor) (PC-T-007) | Resolved in S39 for the host model (PC LEVEL telemetry with WC fallback); the physical PC LEVEL sensor driver remains hardware bring-up | follow-up (hardware) |

## Unsupported-driver policy

No driver stub returns a fabricated success value. Drivers that are not yet
implemented either do not exist (feature not compiled) or return an explicit
error; there are no fake-passing HAL calls in the skeletons (SYS-T-007).

## GP-01 baseline exclusions

| Item | Status | Note |
| --- | --- | --- |
| Multi-PC (>1 PC) configuration (COM-T-001) | REJECTED (baseline) | Simulator extension only; the baseline capability validator must refuse it explicitly, never silently expand scope. |
| Automatic DST (SYS-T-004) | NOT in first release | Baseline uses valid UTC + configured fixed offset, labelled in the UI (GR-15). |
| Auto blank-node discovery (COM-T-002) | NOT REQUIRED | Offline identity programming is the complete path; discovery is bounded unicast over provisioned addresses. |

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
| Playwright browser + mobile/keyboard acceptance (UI-T-005) | BLOCKED | Node.js absent in this environment; the `webui/` frontend now has a minimal Playwright project (`package.json`, `playwright.config.js`, `tests/acceptance.spec.js`) authored for SC59/SC60/SC79-SC84, but it cannot run without Node + `npx playwright install`. The gates fall back to the C integration suite (`test_wc_api.c`, `test_concurrent.c`) plus manual `file://` checks |
| 96 file-driven YAML scenario cases (SIM-T-004) | COMPLETE (S21) | SC01-SC96 authored and passing (98 files; SC37/SC38 split PC/VC), plus SC097-SC099 end-to-end watering-loop cases |
| Target high-water-mark / interrupt-latency (SYS-T-014) | DEFERRED | host FreeRTOS stack measurements do not replace target measurements; needs hardware bring-up |
| CCU lwIP + Pico SDK boot stage 2 (SYS-T-014) | PARTIAL (S39) | `wc_ccu` now links FreeRTOS, cyw43/lwIP, the real Pico UART driver and the four-task set; HTTP/SSE/PSU/storage tasks are explicit "not wired" until silicon bring-up |
| Host FreeRTOS `configUSE_TIMERS` (SYS-T-013) | LIMITATION | V11.1.0 POSIX port hangs when the software-timer daemon starts first; host keeps `configUSE_TIMERS=0` and uses a software heartbeat monitor for stall detection |

## S31 RS-485 runtime note

The portable on-wire loop (`shared/comm/{stream_parser,node_runtime,master_runtime}.c`,
`hal/include/byte_link.h`, `hal/mcu/uart_byte_link.c`) now links into every
target image, and `pc`/`vc` `main.c` poll it through the `irr_uart_driver_t`
seam. The STM32G0 LL driver + CMSIS device/core headers are vendored
(`third_party/stm32g0/`), and a real polling USART driver
(`hal/mcu/stm32g0/uart_driver_stm32g0.c`) is pin-muxed from `requirements/input_documents/`
(PC: USART1 PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1). What remains is on-wire
hardware verification: the driver is unverified on silicon, runs on HSI16
(no PLL), and has no measured DE-turnaround timing (COM-T-004).

## S39 resolutions and remaining gates

| Item | Status | Note |
| --- | --- | --- |
| WebUI minify/gzip acceptance (UI-T-003) | RESOLVED | `test_webui_serve` builds the dist tree with `tools/minify.py`, serves it through the shared host static helper, and checks gzip + the `..` traversal guard |
| CCU dynamic heap on STM32G0 (SYS-T-017) | RESOLVED | `pc`/`vc`/`wc_psu` use static allocation only (`configTOTAL_HEAP_SIZE=0`, no `heap_4.c`); idle/timer hooks in `hal/mcu/freertos/static_memory.c` |
| PC LEVEL tank source (PC-T-007) | RESOLVED (host) | `PcState.level_ml/level_valid` round-trips over `IRR_MSG_TELEMETRY`; the WC projection uses it and falls back to `tank_*_ml` when stale. Real PC LEVEL sensor driver remains hardware bring-up |
| `IRR_RECUR_MONTHLY` (WC-F-003) | RESOLVED | Shared scheduler supports monthly day-of-month (clamped to month end); per-zone schedules bind when authored, legacy global schedule remains the fallback |
| `/config/zones/retype` (UI-F-004) | RESOLVED | Line network type (`line`/`trunk`/`pyramid`) is modeled, serialized, editable, and reflected in `/config/zones` |
| Zone persistence (FLS-T-012) | RESOLVED (host) | Two-slot zone region with CRC24; torn writes keep the previous set; a valid region suppresses legacy seeding |
| Comm load check-run (COM-T-011) | RESOLVED (host) | Check id 6 evaluates the real wire budget for 32 VC / 115200 and records poll/lease/utilization |
| Sim driver faults (FLT-T-003) | RESOLVED (host) | Per-node RX overrun, DE turnaround, teardrop and ADC latency, exposed via `POST /topology/driver-faults` |
| SD long-term history + streaming export (FLS-T-011) | RESOLVED (host) | 144000-slot ring (100 days at 1/min) and chunked export; host SD substitute is byte-addressable, real SD needs block-aware history |
| WiFi provisioning flow | RESOLVED (portable) | Credential state machine, `/config/network`, LED priority and URL/QR placeholder; radio/OLED/LCD/buzzer/button drivers remain hardware gates |
| CCU Phase C silicon verification (SYS-T-014) | OPEN | The four-task image builds with a real Pico UART driver; HTTP/SSE, PSU UART protocol and durable storage remain explicit "not wired" tasks until credentials/pins/media are confirmed |
| CCU UART pin map (COM-T-004) | OPEN | Driver uses UART1 GP8/GP9 + DE GP7 (chosen defaults); confirm against the CCU schematic |
| Real SD block layer (FLS-T-004) | OPEN | Host substitute uses erase_size 1; the real SD medium needs a block-aware history/index layer |
| VC record/config_store trim (FLS-T-002) | DEFERRED | `record.c`/`config_store.c` stay linked for `irr_vc_selfcheck`'s identity commit path (compile-level reservation) |
