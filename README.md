# Irrigation System — firmware, host simulator and Web UIs

A portable, deterministic irrigation controller stack: four MCU roles (WC CCU,
WC PSU, PC, VC), a host-side deterministic simulator, and two lightweight Web
UIs (product WC UI + simulator UI). The work is driven by
`plans/irrigation-system-plan.md`; the step-by-step build record is
`docs/implementing.md`.

- **Where to start reading**: `docs/ARCHITECTURE.md` (overview),
  `docs/SYSTEM-DESIGN.md` (internals) and `docs/FILE-INDEX.md` (file/function
  index).
- **What was built so far**: `docs/implementing.md` (S01–S39).
- **Known limitations**: `docs/blocked-features.md`.
- **Requirements**: the `requirements/` tree (see `requirements/README.md`),
  sourced from `requirements/input_documents/`.

## Repository layout

| Path | Contents |
| --- | --- |
| `requirements/` | Numbered requirement tree (`README.md`, per-subsystem F/T files, traceability) plus source `input_documents/` |
| `plans/` | Execution plans (requirements, scenarios, steps, follow-up and modernization work) |
| `docs/` | As-built reference docs (architecture, system design, modules, storage, API, testing, index, implementation record, budgets, limitations) |
| `shared/comm/` | Portable C11 codec/CRC/link/JSON/HTTP plus the on-wire node & master runtime (`stream_parser`, `node_runtime`, `master_runtime`, `bus_byte_link`) |
| `shared/data/` | Portable C11 durable-storage stack (media, records, history, update) |
| `shared/control/` | Portable C11 control primitives (time, units, scheduler, moisture, …) |
| `shared/net/` | Portable C11 transport-agnostic HTTP/SSE core |
| `controllers/` | Role application logic: PC/VC (C11), WC CCU/PSU (C++17), WC API |
| `sim/` | Host-only C++17 simulator (world model, deterministic engine, scenario runner, simulator API) |
| `hal/` | Hardware abstraction (host adapters, MCU startup, FreeRTOS configs) |
| `firmware/` | Cross-compiled target ELF definitions and linker scripts |
| `apps/` | Host executables (`sim_wc_server`, shared static-file serving) |
| `cmake/` | CMake helpers: warnings, Unity, target deps, size gate, Arm toolchain |
| `tools/` | Repository tooling (`minify.py` for the Web UI asset pipeline) |
| `tests/` | Unit, integration and RTOS tests |
| `webui/`, `testui/` | Static product / simulator Web UI assets |
| `configs/`, `scenarios/` | YAML fixtures and behavioral scenarios |
| `.github/` | CI workflow (`ci.yml`) |

Root scripts: `rebuild.sh` (host/target build), `rebuild.doc.sh` (Doxygen docs),
`start.sh` / `stop.sh` (merged WC + simulator server lifecycle). Generated trees
(`build/`, `.run/`) are not committed.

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
- Options: `--config-dir <dir>` (default `configs`), `--workdir <dir>` (default `<exe-dir>/../scenario-runs`, e.g. `build/host/scenario-runs`).

### 2. WC product API (main Web UI backend)

```sh
./build/host/bin/sim_wc_server    # WC (8080) + simulator (8081) in one process
```

Serves the `/api/v1` product routes on port 8080 and the simulator routes on
8081 from a single process (see §3). All PCs and VCs sit on **one** simulated
RS-485 bus; the WC discovers them by broadcasting a discovery `HELLO` and reports
them via `/devices`, `/network` and `/config/zones`. Each VC is a flower-watering
valve on its own hydraulic line, so the watering plan is **per VC** (one
destination per VC, plus one per VC-less line): a delivery opens that VC's valve
and the owning PC's line outlet. The WC host model's physical/observed fields
(tank capacity, pump, valves, degraded) are projected from the simulator, and WC
`POST /control/pump` / `/control/valves` forward back. A host-only `WateringLoop`
(fed by the WC schedule) runs on the sim tick and drives
`VcOpen`/`VcClose`/`PcStart` over the bus; its run state is exposed via
`/watering/status`. Watering is **autonomous**: the loop is driven by the tick
(both on the CCU firmware and in the simulator), never by a web client — the web
UI only configures and observes. Open `http://127.0.0.1:8080/` in a browser,
or query directly:

```sh
curl http://127.0.0.1:8080/api/v1/status
curl http://127.0.0.1:8080/api/v1/telemetry/current
curl http://127.0.0.1:8080/api/v1/network
curl http://127.0.0.1:8080/api/v1/telemetry/devices
curl http://127.0.0.1:8080/api/v1/control
curl http://127.0.0.1:8080/api/v1/config/lanes
curl http://127.0.0.1:8080/api/v1/config/vc
curl http://127.0.0.1:8080/api/v1/maintenance
curl http://127.0.0.1:8080/api/v1/watering/status
curl "http://127.0.0.1:8080/api/v1/history/logs?channel=telemetry&limit=10"
curl "http://127.0.0.1:8080/api/v1/history/usage"
curl "http://127.0.0.1:8080/api/v1/history/export?format=csv"   # chunked stream
curl http://127.0.0.1:8080/api/v1/config/network
curl -X POST http://127.0.0.1:8080/api/v1/config/network \
  -H 'Content-Type: application/json' \
  -d '{"ssid":"GardenNet","passphrase":"correct-horse"}'
curl -X POST http://127.0.0.1:8080/api/v1/config/zones/retype \
  -H 'Content-Type: application/json' -d '{"pc":1,"line":1,"kind":1}'
```

History export streams from the long-term SD ring in bounded chunks (the hot
FRAM ring is the fallback); zone edits and WiFi credentials persist across a
`--persist` restart.

The Web UI is a single-page hash router with nine sections:

- **Dashboard** (`#dashboard`) — Status Card (overall OK/Wrn, uptime/battery/flow,
  tank capacity in ml + fullness %, reserve + environmental gauges), Debug Panel
  (expand + navigate), and a scrollable Log List with cursor paging.
- **Control** (`#control`) — mode selection (AUTO/SLAVE/TEST), pump toggle,
  per-valve open/close (`POST /control/*`), pump selection (auto/main/reserve),
  PWR1/PWR2 power lines + ready-for-power-off, and the watering run state.
- **Watering** (`#watering`) — watering mode, schedule, per-zone (per-VC)
  irrigation cards + zone editing (`/config/zones`), and manual start/stop/abort.
- **Diagnostics** (`#diagnostics`) — health overview, per-device sensor readings,
  active-fault list (WC/PC/VC fault flags), RS-485 network + exchange stats, and
  error logs.
- **Configuration** (`#configuration`) — WiFi provisioning (`/config/network`,
  SSID/passphrase + local URL/QR placeholder), network panel (`/network`),
  per-VC configuration (`/config/vc`), controller settings
  (`/config/settings`), and the zone tree with network-type editing.
- **Maintenance** (`#maintenance`) — tank status (op/capacity/commissioned/
  ready-for-power-off) + fill/blow-out/load.
- **History** (`#history`) — telemetry canvas chart (`/history/telemetry`, with
  optional device/sensor filters), water usage (`/history/usage`), watering
  journal (`/history/logs?channel=watering`), log paging and CSV/JSON export.
- **System Checks** (`#system-checks`) — self-test scenarios (minimal/medium/
  maximum) + check-run report.
- **Updates** (`#updates`) — firmware role picker, upload (CRC-32 hash), progress,
  activate.

All mutations are `POST` and identifiers ride in the JSON body or query string
(no path parameters); see `docs/API.md` for the full route/JSON contract.

### 3. Simulator API (debug/test Web UI)

```sh
./build/host/bin/sim_wc_server --fixture path   # optional: topology fixture path
```

Serves the host-only simulator routes and the `testui/` page on port 8081 (the
same process also serves the WC `webui/` on 8080). Open `http://127.0.0.1:8081/`
in a browser, or query directly:

```sh
curl http://127.0.0.1:8081/api/v1/world
curl http://127.0.0.1:8081/api/v1/topology
curl -X POST http://127.0.0.1:8081/api/v1/topology/pc \
  -H 'Content-Type: application/json' -d '{"pc":1,"pump_on":true}'
```

The two listeners (8080 vs 8081) share one process and one in-memory topology.
See `docs/API.md` for the full route/JSON contract.

The simulator UI is a two-panel page: the left panel shows the configurable
device tree (a mandatory **WC** → **PCs** → four irrigation **lines** each →
0–30 **VCs**), and the right panel shows the properties of the selected object.
Each object exposes editable simulation parameters and per-object fault
checkboxes (e.g. WC peripheral faults, PC leak/pump/valve faults, line break, VC
sensor/valve faults). The backend also simulates the hydraulic environment by
default: a VC reports pressure only when its PC pump is on, the line valve is
open and the line is not broken — unless `physical_sim` is disabled.

The configured structure is persisted as `configs/simui_topology.json`
(CWD-relative default, overridable via `--fixture`); it is loaded on startup
(falling back to the default WC + 1 PC + 4 lines, 2/1/1/0 VCs) and round-tripped
by the `POST /api/v1/topology/save` and `/load` routes. The legacy ground-truth
(`/world`), numeric fault-injection (`/faults`), execution-control (`/control`),
and engine routes remain unchanged. Scenario execution is now explicit isolated
fixture evidence rather than the old ignored-input built-in reach check:

```sh
# Model-only example; no owner provisioning or watering permission is implied.
./build/host/bin/sim_wc_server --ephemeral --scenario-jobs
# Or opt in through the existing launcher:
SCENARIO_JOBS=1 ./start.sh
```

The Simulator UI reads a registered catalog and requires a selected exact file.
Jobs run in a separate headless process, not the live world's HAL context. Status,
scoped cancellation, limits and bounded captured records are available; progress
is explicitly unknown rather than a fabricated percentage. Active/owned/recovering
control is not silently stopped for tests. Results never qualify physical hardware
or grant owner authority. Without opt-in/dependencies, execution is unavailable,
not a built-in substitute. See `docs/API.md` for limits and coverage details.

Both UIs use relative API URLs and must be served from their own listener;
`file://` and cross-origin mutation access are deliberately unsupported. The
server rejects foreign/null origins, cross-site fetch metadata and browser-simple
body media types before mutation routing. JSON and binary clients without Origin,
and existing bodyless command clients, remain supported. Wildcard CORS has been
removed. Trusted hosts, listener-port matching and API read/preflight containment
are now enforced by the host service. This is not authentication: native clients
can forge headers, and session-token/TLS/target transport qualification remain
GP-26 work. Both the server and `start.sh` default to `127.0.0.1`. LAN exposure
requires an explicit opt-in and configured hosts (see §4).

### 4. Connecting from another device (LAN)

Both listeners bind `127.0.0.1` by default (local only). To reach the WC and
simulator UIs from a second notebook on the same network, bind the server to the
LAN:

Replace `192.168.1.20` below with an address assigned to this server:

```sh
# Exposure-only ephemeral example; this does not provision or arm an owner.
./build/host/bin/sim_wc_server --ephemeral --bind 192.168.1.20 --allow-lan

# Wildcard bind also requires explicit trusted DNS names or IPv4 addresses.
./build/host/bin/sim_wc_server --ephemeral --bind 0.0.0.0 --allow-lan --trusted-host 192.168.1.20

# Inspect the launcher's existing JSON-mode command without starting or writing state.
BIND=0.0.0.0 ALLOW_LAN=1 TRUSTED_HOSTS=192.168.1.20,garden.local ./start.sh --dry-run
# Remove --dry-run to launch. The binary still validates the host-name grammar.
```

Then open `http://<host-lan-ip>:8080/` (WC) and `http://<host-lan-ip>:8081/`
(simulator) from the other device. The product UI uses a relative API base
(`webui/js/api.js`), so no frontend change is needed. This is local containment,
not authentication or Internet-exposure protection: keep the service behind a
trusted network/firewall, never on a public network. Up to eight distinct
`--trusted-host` names may be provided, without ports or wildcards; DNS must resolve
those names to the server. A specific numeric bind address is trusted automatically.
For a qualified persistent owner, add the exposure flags to the existing explicit
storage/profile command rather than replacing its provisioning/qualification flow.

## Build instructions

There are two build options, exposed as CMake presets:

- **`sim`** — the simulation platform (host): WC/sim servers, the shared
  watering-schedule / RS-485 codec / config / history cores, and all tests. It
  **also** runs the cross-compiled firmware build + RAM/FLASH size gate as a
  build step (see below), so one command covers both platforms.
- **`target`** — the target firmware (cross-compile): STM32G0 (`pc`, `vc`,
  `wc_psu`) **and** RP2350 (`wc_ccu`) ELFs, each RAM/FLASH size-gated.

```sh
# Simulation platform (host) + firmware size gate
cmake --preset sim && cmake --build --preset sim
ctest --test-dir build/host --output-on-failure --no-tests=error

# Same through the helper: build, tests, and a verified size summary
./rebuild.sh              # incremental when inputs are unchanged, clean when they changed
./rebuild.sh --cold       # also rebuild build/target from scratch

# Target firmware only (cross-compiled, STM32G0 + RP2350)
cmake --preset target && cmake --build --preset target
```

The size gate is self-verifying: the firmware inputs are content-hashed, an
unchanged run skips the target tree entirely, and a changed input set (or a
missing gate report) forces a clean target rebuild. Each report records that
hash, and the summary rejects a report that is missing, older than the ELF, or
inconsistent with a fresh `arm-none-eabi-size` measurement. CTest runs the same
check as `firmware_size_reports`, so build + `ctest` is sufficient without
`rebuild.sh`.

`IRR_WEBUI_MINIFY` (default ON outside `Debug`) minifies and gzips the Web UI
into `build/host/webui/webui_dist/` and `build/host/testui/testui_dist/`; the
`webui_dist` target produces them, and `Debug` serves the plain source tree.

The `sim` build's `firmware` step (enabled by `IRR_BUILD_TARGET=ON`, default)
configures and builds `build/target`. Every firmware target runs a post-build
RAM/FLASH gate: on failure the build stops and prints the sizes plus the reason,
e.g. `size_check[pc]: SIZE GATE FAILED - flash 11812/47104 B (25%), ram
4512/5000 B (90%), ram headroom 9% - RAM headroom 9% < required 20%`.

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

Artifacts: `build/target/bin/<role>.elf`, plus `.map`, `.hex`, `.bin` and a
`<role>.size.json` report. Every target runs a post-build RAM/FLASH gate
(`cmake/size_check.cmake`): it fails the build when RAM headroom drops below 20%
or a binary overflows its region. The `wc_ccu` image links the full Pico SDK +
FreeRTOS + lwIP + cyw43 stack (see `firmware/CMakeLists.txt`); the Arm GNU
toolchain resolves from `~/.local/arm-none-eabi-toolchain` first, then `/usr`.
The Pico SDK is vendored under `third_party/pico-sdk` (tag 2.1.1, with the
`cyw43-driver` and `lwip` submodules initialized).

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

See `docs/TESTING.md` for the full matrix of which test covers which behavior.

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
`set`, `world.add_water`. See `docs/TESTING.md` §6 for the full observation,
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
ticks). See `docs/TESTING.md` for details.

## Documentation index

- `plans/irrigation-system-plan.md` — canonical plan (requirements, scenarios, steps).
- `docs/GUIDE.md` — hub + table of contents for the supplementary docs.
- `docs/ARCHITECTURE.md` — top-down shape: layering, roles, controllers, protocols, storage shape, simulation.
- `docs/SYSTEM-DESIGN.md` — internals: shared-source composition, persistence service
  guarantees, diagnostics, operations, extending.
- `docs/MODULES.md` — per-module reference with public APIs.
- `docs/STORAGE.md` — durable-storage stack and on-media formats.
- `docs/BUILD.md` — CMake targets, toolchains, warnings, dependencies, tools/scripts.
- `docs/API.md` — WC + simulator HTTP/JSON/SSE contract.
- `docs/TESTING.md` — test suites, how to add tests, scenario authoring.
- `docs/FILE-INDEX.md` — directory map + file and function index for fast navigation.
- `docs/implementing.md` — step-by-step implementation record (S01–S39).
- `requirements/input_documents/` — original source requirements.
- `requirements/README.md` — the numbered requirement tree (index, scheme, process, traceability).
- `docs/capability-matrix.md` — fixed parts, pin/peripheral matrix and commissioning register.
- `docs/resource-budgets.md` — buffer, stack, firmware and storage budgets.
- `docs/memory-partitions.md` — flash/SRAM regions and measured usage.
- `docs/standalone-diagnostic-cli.md` — standalone diagnostic CLI contract.
- `docs/blocked-features.md` — unsupported/deferred/blocked register.
- `plans/documentation-plan.md` — documentation-system plan.

Generated API documentation (Doxygen) is built with `./rebuild.doc.sh` into
`build/docs/doxygen/html/`.
