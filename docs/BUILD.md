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

## 8. Prerequisites

Host build and tests:

- Linux, CMake **3.20+**, a C11/C++17 compiler (GCC or Clang), Make or Ninja.
- No network access is needed: Unity, yaml-cpp and FreeRTOS are vendored under
  `third_party/` and consumed via `FETCHCONTENT_SOURCE_DIR_*` overrides.

```sh
# Debian/Ubuntu host toolchain
sudo apt-get update
sudo apt-get install -y cmake gcc g++ make

# Optional: API documentation (see §9)
sudo apt-get install -y doxygen graphviz
```

Cross-compiled targets additionally need the Arm GNU toolchain (resolved from
`~/.local/arm-none-eabi-toolchain` first, then `/usr`) and the vendored Pico SDK
under `third_party/pico-sdk` (tag 2.1.1 with `cyw43-driver` and `lwip`
submodules initialized).

## 9. Tooling and scripts

| Tool / script | Purpose |
| --- | --- |
| `rebuild.sh [sim\|target] [--cold]` | Configure + build (`sim` also runs CTest and the verified size summary); `--cold` also deletes `build/target`; default `sim` |
| `rebuild.doc.sh` | Configure/run the Doxygen `docs` target and print the HTML output path |
| `start.sh` | Start the merged server (`sim_wc_server`) with persistence; opens WC (8080) and simulator (8081); `BIND`/`WC_PORT`/`SIM_PORT` env overrides |
| `stop.sh` | Stop the merged server by PID/port |
| `tools/minify.py` | Minify + gzip the Web UI asset trees into `build/host/{webui,testui}/*_dist/` (driven by the `webui_dist` CMake target; `IRR_WEBUI_MINIFY`) |
| `cmake/firmware_inputs.cmake` | Content hash of the firmware image inputs (sources, toolchain, build type, board) |
| `cmake/firmware_build.cmake` | Hashes firmware inputs; skips the target tree when unchanged, otherwise configures and rebuilds it clean |
| `cmake/size_check.cmake` | Post-build RAM/FLASH gate; fails a target when it overflows or RAM headroom < 20%; embeds the input hash in the report |
| `cmake/size_summary.cmake` | Verifies `*.size.json` against the gate manifest and current ELFs, then prints the consolidated report (`size-summary` target) |
| `.github/workflows/ci.yml` | CI: install build tools, configure/build host Debug, run CTest, upload JUnit |

CMake presets (`CMakePresets.json`): `sim` (host + firmware size gate) and
`target` (cross-compiled firmware only). Typical flows:

```sh
./rebuild.sh                 # host build + tests + size gate
./rebuild.sh --cold          # same, but rebuild build/target from scratch
./rebuild.sh target          # target firmware
cmake --preset sim && cmake --build --preset sim && ctest --test-dir build/host --output-on-failure
```

The sim build hashes the firmware image inputs (sources, toolchain, build type,
board) on every run. When the hash matches the last successful build and every
expected ELF/report is present with the same hash, the whole target tree is
skipped: no configure and no build. Otherwise `cmake/firmware_build.cmake`
configures `build/target` once and rebuilds with `--clean-first`, so a changed
source cannot be skipped by Make's mtime detection (restored files, clock skew).
The hash is also recorded in each report, and `size_summary.cmake` (also run by
the `firmware_size_reports` CTest case) rejects a report whose hash does not
match the manifest, whose timestamp predates its ELF, or whose numbers do not
match a fresh `arm-none-eabi-size` measurement. The summary only verifies; it
never triggers a target build. A stale report fails the run instead of printing
old "OK" numbers; `./rebuild.sh --cold` forces a full rebuild of the host and
target trees, and deleting a report/ELF (or any input change) triggers the
clean rebuild automatically on the next build. A missing `arm-none-eabi-gcc`
with `IRR_BUILD_TARGET=ON` is a configure error; pass `-DIRR_BUILD_TARGET=OFF`
for a host-only build. Setting `-DIRR_GATE_HASH_PICO_SDK=ON` includes the
vendored Pico SDK in the input hash.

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
