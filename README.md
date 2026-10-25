# Irrigation System — firmware, host simulator and Web UIs

A portable, deterministic irrigation controller stack: four MCU roles (WC CCU,
WC PSU, PC, VC), a host-side deterministic simulator, and two lightweight Web
UIs (product WC UI + simulator UI). The work is driven by
`plans/irrigation-system-plan.md`; the step-by-step build record is
`implementing.md`.

- **Where to start reading**: `plans/ARCHITECTURE.md` (overview) and
  `FILE-INDEX.md` (file/function index).
- **What was built so far**: `implementing.md` (S01–S23).
- **Known limitations**: `docs/blocked-features.md`.

## Repository layout

| Path | Contents |
| --- | --- |
| `plans/` | The canonical plan + supplementary docs (architecture, modules, storage, API, testing) |
| `shared/comm/` | Portable C11 codec/CRC/link/JSON/HTTP (transport-agnostic) |
| `shared/data/` | Portable C11 durable-storage stack (media, records, history, update) |
| `shared/control/` | Portable C11 control primitives (time, units, scheduler, moisture, …) |
| `controllers/` | Role application logic: PC/VC (C11), WC CCU/PSU (C++17), WC API |
| `sim/` | Host-only C++17 simulator (world model, deterministic engine, scenario runner, simulator API) |
| `hal/` | Hardware abstraction (host adapters, MCU startup, FreeRTOS configs) |
| `firmware/` | Cross-compiled target ELF definitions and linker scripts |
| `apps/` | Host executables (`wc_server`, `sim_server`) |
| `tests/` | Unit, integration and RTOS tests |
| `webui/`, `testui/` | Static product / simulator Web UI assets |
| `configs/`, `scenarios/` | YAML fixtures and behavioral scenarios |

## Quick start

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure --no-tests=error
```

Requirements: Linux, CMake 3.20+, a C11/C++17 compiler (GCC or Clang), Make or
Ninja. No network access is needed: the third-party dependencies (Unity v2.6.1,
yaml-cpp 0.8.0, FreeRTOS V11.1.0) are vendored under `third_party/` and consumed
via `FETCHCONTENT_SOURCE_DIR_*` overrides.

## Manual execution

### 1. Headless scenario runner

Run a YAML behavioral scenario against a fixture:

```sh
./build/host/bin/irrigation-sim scenarios/example_pass.yaml
./build/host/bin/irrigation-sim scenarios/example_fail.yaml   # exits 1 (assertion failure)
```

- Exit code `0` = all assertions passed, `1` = assertion failed, `2` = schema/parse error.
- The machine-readable report is written to `<id>.json` and echoed to stdout.
- Options: `--config-dir <dir>` (default `configs`), `--workdir <dir>` (default `.`).

### 2. WC product API (main Web UI backend)

```sh
./build/host/bin/wc_server 8080    # WC product API -> main WebUI backend
```

Serves the `/api/v1` product routes. Open `webui/index.html` in a browser (via
`file://`), or query directly:

```sh
curl http://127.0.0.1:8080/api/v1/status
curl http://127.0.0.1:8080/api/v1/telemetry/current
curl http://127.0.0.1:8080/api/v1/control
curl http://127.0.0.1:8080/api/v1/config/lanes
curl "http://127.0.0.1:8080/api/v1/history/logs?channel=telemetry&limit=10"
curl "http://127.0.0.1:8080/api/v1/history/export?format=csv"
```

The Web UI is a single-page hash router with five sections:

- **Dashboard** (`#dashboard`) — Status Card (uptime/battery/flow/capacity),
  Debug Panel (expand + navigate), and a scrollable Log List with cursor paging.
- **Control** (`#control`) — mode selection (AUTO/SLAVE/TEST), pump toggle and
  per-valve open/close (`POST /control/*`).
- **Diagnostics** (`#diagnostics`) — health overview, check-run controls + report
  (`/check-runs`), and error logs.
- **Configuration** (`#configuration`) — watering mode, schedule settings and
  per-lane cards (`/config/*`), plus read-only zone status.
- **History** (`#history`) — telemetry canvas chart (`/history/telemetry`), log
  paging (`/history/logs`) and CSV/JSON export (`/history/export`).

All mutations are `POST` and identifiers ride in the JSON body or query string
(no path parameters); see `plans/API.md` for the full route/JSON contract.

### 3. Simulator API (debug/test Web UI)

```sh
./build/host/bin/sim_server 8081   # simulator API -> debug/test WebUI backend
```

Serves the host-only simulator routes (world ground truth, fault injection,
execution control, scenario runs). Open `testui/index.html`, or:

```sh
curl http://127.0.0.1:8081/api/v1/world
```

The two listeners are separate (8080 vs 8081) so the simulator stays available
with the WC "off". See `plans/API.md` for the full route/JSON contract.

Both servers emit permissive CORS headers (`Access-Control-Allow-Origin: *`) and
answer `OPTIONS` preflight, so the static `webui/` and `testui/` pages can be
opened directly (via `file://`) and call the APIs cross-origin.

## Build instructions

### Host (debug)

```sh
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host --parallel
```

### Sanitizer (ASan + UBSan)

```sh
cmake -S . -B build/sanitize -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize --parallel
ctest --test-dir build/sanitize -E 'rtos_' --output-on-failure --no-tests=error
```

RTOS tests are excluded from sanitizer runs (FreeRTOS vendor code + real-time
timing under ASan is not meaningful).

### Target (cross-compiled, STM32G0 + RP2350)

```sh
cmake -S . -B build/target \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build/target --parallel
```

Artifacts: `build/target/bin/<role>.elf`, plus `.map`, `.hex`, `.bin`. The Arm
GNU toolchain resolves from `~/.local/arm-none-eabi-toolchain` first, then `/usr`.

### Debugging

- Host binaries are built with `-g` (Debug). Run a single test under `gdb`:
  `gdb --args ./build/host/bin/test_pc`.
- `-DIRR_WARNINGS_AS_ERRORS=ON` treats project warnings as errors.
- A JUnit report: `ctest --test-dir build/host --output-junit junit.xml`.
- Warnings policy: portable core (`irr_shared_c`) is strict
  (`-Wconversion -Wshadow -Wundef -Wformat=2 -Wnull-dereference`); the simulator,
  WC PSU and test bases use `-Wall -Wextra -Wpedantic`. Vendor sources (Unity,
  FreeRTOS) are excluded.

## Testing instructions

```sh
ctest --test-dir build/host --output-on-failure --no-tests=error   # everything
ctest --test-dir build/host -L unit --output-on-failure            # unit only
ctest --test-dir build/host -L integration --output-on-failure     # loopback HTTP
ctest --test-dir build/host -L rtos --output-on-failure            # FreeRTOS
```

Labels: `unit`, `integration`, `rtos`, `scenario` (the file-driven cases). Adding a
test:

- C unit test → `irr_add_unit_test(<name> unit/<file>.c)` in `tests/CMakeLists.txt`.
- C++ simulator test → `irr_add_cpp_unit_test`.
- Loopback HTTP integration → `irr_add_wc_api_integration_test` /
  `irr_add_sim_api_integration_test` / `irr_add_concurrent_test`.
- FreeRTOS test → `irr_add_rtos_test(<name> <file>.c)` in `tests/rtos/CMakeLists.txt`.

FreeRTOS host tests terminate by calling `_exit(verdict)` from the worker/monitor
task once the verdict is known, rather than `vTaskEndScheduler()`. The FreeRTOS
V11.1.0 POSIX port's scheduler shutdown has a race that can deadlock the test;
keep this convention in new `irr_add_rtos_test` cases.

See `plans/TESTING.md` for the full matrix of which test covers which behavior.

## Test scenario editing

Scenarios and fixtures are versioned YAML. Two kinds exist:

1. **Timeline examples** (`scenarios/example_pass.yaml`, `example_fail.yaml`):
   static observation timeline (`inputs` + `assertions`) — harness demos only.
2. **Behavioral scenarios** (`scenarios/sc*.yaml`): a timed `actions` list drives
   the *real* `irr_pc_t` / `irr_vc_t` controller cores against the hydraulic
   world model, and `assertions` check controller/world observations.

**Behavioral scenario** (schema `1`):

```yaml
schema: 1
id: SC028                       # unique, machine-readable id
config: default                 # fixture name (configs/<name>.yaml)
seed: 1
duration_ms: 10000
actions:                        # timed commands + fault/signal injection
  - at_ms: 0
    type: pc.start
    valve: 0
    volume_ul: 10000            # microlitres
    deadline_us: 60000000       # relative to at_ms
    permit_us: 60000000
  - at_ms: 1600
    type: set
    signal: main_pump_failed    # discrete input signal
    value: 1
assertions:
  - kind: eventually_within     # always | never | eventually_within | finally
    observation: pc.pump_sel    # pc.* / vc.<id>.* / world.*
    op: eq                      # lt | le | eq | ge | gt
    value: 1
    within_ms: 10000            # eventually_within only
```

Action types: `pc.start/stop/renew/reset`, `vc.command/reset`, `fault.inject/clear`,
`set`, `world.add_water`. See `plans/TESTING.md` §6 for the full observation,
action and signal vocabulary.

**Config fixture** (`configs/<name>.yaml`):

```yaml
schema: 1
name: default
topology:
  devices:
    - { id: wc, role: wc, serial: WC-0001 }
    - { id: pc, role: pc, serial: PC-0001, outlets: 4 }
    - { id: vc1, role: vc, serial: VC-0001 }
  networks:
    - { id: pyramid1, type: pyramid, outlet: 1,
        destinations: [ { id: pyr1a, plants: 4 } ] }
profiles:
  flow_ml_per_min: 750.0
  dose_ml_per_plant: 50.0
  ul_per_pulse: 500.0           # optional (default 500)
  prime_ms: 1500.0              # optional (default 1500)
  coast_ms: 1000.0              # optional (default 1000)
physical:
  observations:
    tank_level_ml: { value: 50000, unit: ml }
    pressure_pa:   { value: 0, unit: Pa }
```

Rules: inputs/assertions may only reference observations present in the fixture
(or, for runtime scenarios, the `pc.*`/`vc.*`/`world.*` observations); duplicate
IDs, unknown fields, invalid units, unknown signals and out-of-range values are
rejected by the strict parser. Assertions use `at_ms`/`within_ms` (never ambiguous
ticks). See `plans/TESTING.md` for details.

## Documentation index

- `plans/irrigation-system-plan.md` — canonical plan (requirements, scenarios, steps).
- `plans/GUIDE.md` — hub + table of contents for the supplementary docs.
- `plans/ARCHITECTURE.md` — layering, module map, language split, time model.
- `plans/MODULES.md` — per-module reference with public APIs.
- `plans/STORAGE.md` — durable-storage stack and on-media formats.
- `plans/BUILD.md` — CMake targets, toolchains, warnings, dependencies.
- `plans/API.md` — WC + simulator HTTP/JSON/SSE contract.
- `plans/TESTING.md` — test suites, how to add tests, scenario authoring.
- `FILE-INDEX.md` — file and function index for fast navigation.
- `implementing.md` — step-by-step implementation record (S01–S23).
- `docs/blocked-features.md` — unsupported/deferred/blocked register.
