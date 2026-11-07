# Build System

CMake layout, targets, toolchains and warning policy. For the run commands see
`README.md`.

## 1. Top level

`CMakeLists.txt` sets C11/C++17, separates host and target builds, and registers
the subdirectories:

```text
if(CMAKE_CROSSCOMPILING) -> add_subdirectory(firmware); return()
shared/  controllers/  hal/  sim/  apps/  [tests/]
```

- Host/sanitizer builds configure the full stack.
- A target build sets `-DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake`,
  which early-returns into `firmware/` only.

## 2. Libraries

| Library | Language | Sources |
| --- | --- | --- |
| `irr_shared_c` | C11 | `shared/comm`, `shared/data`, `shared/control`, `shared/net` |
| `irr_pc`, `irr_vc` | C11 | `controllers/pc`, `controllers/vc` |
| `irr_wc_ccu` | C++17 | `wc_coordinator`, `check_coordinator`, `check_run_c_api`, `watering_loop` |
| `irr_wc_psu` | C++17 | `psu_controller` |
| `irr_wc_api` | C11 | `wc/api/wc_api.c` (links `irr_wc_ccu` for the C bridge) |
| `irr_host` | C | `sim/core/engine.c` |
| `irr_sim` | C++17 | `sim/world/*` (incl. `wc_projection.cpp`), `sim/scenario/*` (links yaml-cpp) |
| `irr_sim_api` | C++17 | `sim/api/sim_api.cpp` |
| `irr_host_net` | C | `hal/host/socket.c` (host-only POSIX) |
| `irr_hal_host` / `irr_hal_mcu` | interface | include-dir + `irr_shared_c` |

## 3. Executables

| Target | Type | Notes |
| --- | --- | --- |
| `sim_wc_server` | host | merged WC (8080) + simulator (8081) server, single-threaded `select()` loop |
| `irrigation-sim` | host | headless YAML scenario runner |
| `pc`, `vc`, `wc_psu`, `wc_ccu` | cross | target ELFs (see below) |

## 4. Target (firmware) build

`firmware/CMakeLists.txt` defines `irr_add_stm32g0_firmware(name app_length heap main)`
for the three STM32G0 roles and a separate `wc_ccu` target for the RP2350.

| Target | MCU | App origin / length | RAM |
| --- | --- | --- | --- |
| `pc` | STM32G030K8 | 0x08004000 / 0xB800 (46 KiB) | 8 KiB |
| `wc_psu` | STM32G030K6 | 0x08004000 / 0x3800 (14 KiB) | 8 KiB |
| `vc` | STM32G030F6 | 0x08004000 / 0x3800 (14 KiB) | 8 KiB |
| `wc_ccu` | RP2350 (Pico 2 W) | 4 MiB XIP | 512 KiB |

`irr_attach_freertos(target CM0)` links the FreeRTOS CM0 port (heap_4, timers);
`wc_ccu` is the non-FreeRTOS placeholder (Pico SDK boot stage 2 deferred).

## 5. Toolchain

`cmake/toolchains/arm-none-eabi.cmake` resolves `arm-none-eabi-gcc` from
`~/.local/arm-none-eabi-toolchain` first, then `/usr`. Newlib headers live under
`<prefix>/usr/include/newlib` (not auto-relocated); C++ standard-library headers
live under `<prefix>/usr/include/newlib/c++/14.2.1`. The toolchain exposes
`IRR_NEWLIB_INCLUDE` and `IRR_CXX_INCLUDE`; C++ target sources add the arch
include dirs (`thumb/v6-m/nofp` for Cortex-M0+, `thumb/v8-m.main/nofp` for M33)
when STL headers are needed, and compile with
`-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit`.

## 6. Warnings

`cmake/warnings.cmake`:

- `irr_set_project_warnings` → `-Wall -Wextra -Wpedantic`.
- `irr_set_strict_warnings` → adds `-Wconversion -Wshadow -Wundef -Wformat=2
  -Wnull-dereference` (applied to `irr_shared_c`).
- `irr_maybe_warnings_as_errors` → honors `IRR_WARNINGS_AS_ERRORS` (default OFF).
- Vendor sources (Unity, FreeRTOS, yaml-cpp) are excluded from the project policy.

## 7. Dependencies (pinned)

- Unity `v2.6.1` (`cmake/unity.cmake`), `UNITY_INCLUDE_DOUBLE`.
- FreeRTOS `V11.1.0` (`cmake/deps_target.cmake` for targets; `tests/rtos` for host).
- yaml-cpp `0.8.0` (`sim/CMakeLists.txt`).

All are fetched via `FetchContent` on first configure.


## S39 build notes

- STM32G0 (`pc`/`vc`/`wc_psu`) use static FreeRTOS allocation:
  `configSUPPORT_DYNAMIC_ALLOCATION=0`, `configTOTAL_HEAP_SIZE=0`, no `heap_4.c`;
  `hal/mcu/freertos/static_memory.c` supplies idle/timer TCB+stacks and the
  application uses `xTaskCreateStatic`.
- `wc_ccu` keeps the dynamic heap (lwIP/cyw43) and now includes
  `hal/mcu/rp2350/uart_driver_pico.c` (UART1 GP8/GP9, DE GP7) plus the four-task
  set in `controllers/wc/ccu/main.c`.
- The PC image no longer links scheduler/moisture/standalone/calibration (audit:
  self-check-only); `vc` keeps record/config_store for the identity commit path.
- `test_webui_serve` builds a minified test dist tree with `tools/minify.py` and
  serves it through the same helper as `sim_wc_server`.
