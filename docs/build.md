# Build and Test

Supported host platform baseline: Linux with CMake 3.20+, a C11 and C++17
compiler (GCC or Clang) and Make (or Ninja). Target MCU cross-compilation is
introduced separately at S02 and is not part of the host build.

## Normal host build

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host --parallel
```

Web UI assets: `-DIRR_WEBUI_MINIFY=ON` (the default outside `Debug`) minifies
and gzips `webui/` and `testui/` into `build/host/webui/webui_dist/` and
`build/host/testui/testui_dist/` via the `webui_dist` target. `Debug` defaults
to `OFF` and the servers serve the source tree verbatim; `test_webui_serve`
accepts the pipeline end to end.

## Running tests

```sh
ctest --test-dir build/host --output-on-failure --no-tests=error
```

`--no-tests=error` makes an empty test run fail instead of passing silently.
Filter by label, for example the unit suite:

```sh
ctest --test-dir build/host -L unit --output-on-failure --no-tests=error
```

JUnit report:

```sh
ctest --test-dir build/host --output-junit build/host/junit.xml
```

## Sanitizer build

AddressSanitizer and UndefinedBehaviorSanitizer run on the portable core and
deterministic harness. They use a separate build directory so results never
mix with the normal build:

```sh
cmake -S . -B build/sanitize -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize --parallel
ctest --test-dir build/sanitize --output-on-failure --no-tests=error
```

## Warnings

Project code builds with `-Wall -Wextra -Wpedantic` and the portable core adds
`-Wconversion -Wshadow -Wundef -Wformat=2 -Wnull-dereference`. Treat warnings
as errors with `-DIRR_WARNINGS_AS_ERRORS=ON`. Vendor sources (Unity, and later
FreeRTOS/SDK/LL drivers) are excluded from the project warning policy.

## Test labels

- `unit` — C11/C++17 unit tests
- `integration` — multi-component host integration tests
- `scenario` — file-driven behavioral scenarios
- `rtos` — FreeRTOS integration tests

Labels are added as the corresponding suites land; the label set itself is
established at S01 so every future test is categorized.

## Target (cross-compiled) build

Firmware skeletons for the four MCU roles build in a separate directory using
the Arm GNU toolchain (`arm-none-eabi-gcc`). The toolchain is resolved from a
user-local prefix first, then `/usr`:

```sh
cmake -S . -B build/target \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build/target --parallel
```

Artifacts land under `build/target/bin/` (`.elf`) and `build/target/firmware/`
(`.map`, `.hex`, `.bin`). See `docs/memory-partitions.md` for region definitions
and `docs/capability-matrix.md` for pin assignments.

## Host HTTP servers (S17/S18/S27/S28/S29/S30)

A single host executable exposes both Web UIs' real APIs (browser acceptance
requires a Node/Playwright toolchain, which is not part of this repository):

```sh
./build/host/bin/sim_wc_server    # WC product API (8080) + simulator API (8081)
```

The WC UI assets live in `webui/`, the simulator UI in `testui/`. They consume the
`/api/v1` endpoints directly; no mocked backend is used for acceptance. The
loopback integration tests (`test_wc_api`, `test_sim_api`, `test_simui_api`,
`test_concurrent`, `test_wc_sim_bridge`) exercise the same routes over real
sockets.

## S39 target notes

- STM32G0 targets use static FreeRTOS allocation (no heap_4); `pc` no longer
  links the scheduler/moisture/standalone/calibration modules.
- `wc_ccu` includes `hal/mcu/rp2350/uart_driver_pico.c` (UART1 GP8/GP9, DE GP7)
  and the four-task set; HTTP/PSU/storage tasks are compile-level until
  hardware bring-up.
