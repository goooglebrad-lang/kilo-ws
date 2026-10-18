# Testing

The test strategy is layered: Unity for C units, CTest orchestration, loopback
socket integration for the HTTP APIs, FreeRTOS POSIX tests for real-time, and a
headless YAML scenario runner for behavioral cases.

## 1. Suites and labels

| Label | Contents | Location |
| --- | --- | --- |
| `unit` | per-module C/C++ unit tests | `tests/unit/test_<module>` |
| `integration` | loopback HTTP integration | `tests/integration/test_{wc_api,sim_api,concurrent}` |
| `rtos` | FreeRTOS POSIX integration | `tests/rtos/rtos_{smoke,progress,overflow,stall}` |
| `scenario` | (reserved) file-driven YAML cases | `irrigation-sim` + `scenarios/*.yaml` |

Run everything:

```sh
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure --no-tests=error
```

Filter by label: `ctest --test-dir build/host -L integration --output-on-failure`.

## 2. Coverage map (test → behavior)

| Test | Covers |
| --- | --- |
| `test_units`, `test_time` | scaled arithmetic, two-clock contract |
| `test_crc24`, `test_hash`, `test_codec`, `test_codec_json` | error detection, codec |
| `test_link`, `test_transport`, `test_discovery`, `test_wire_budget`, `test_host_adapter` | bus/framing/discovery |
| `test_media`, `test_record`, `test_config_store`, `test_revision`, `test_append_log` | storage commit/recovery |
| `test_history`, `test_query`, `test_persist`, `test_update` | durable history/query/update |
| `test_scheduler`, `test_moisture`, `test_standalone` | recurrence, moisture, standalone |
| `test_maintenance`, `test_calibration`, `test_local_ui` | fill/blow-out, calibration, local UI |
| `test_pc`, `test_vc`, `test_psu`, `test_wc_coordinator`, `test_check_coordinator` | role controllers |
| `test_engine`, `test_config`, `test_scenario`, `test_physics`, `test_telemetry` | simulator harness |
| `test_json`, `test_http` | JSON parser, HTTP server core |
| `test_wc_api`, `test_sim_api`, `test_concurrent` | loopback HTTP APIs (incl. concurrent) |
| `rtos_*` | FreeRTOS real-time integration |

## 3. Adding a unit test

1. Create `tests/unit/test_<module>.c/.cpp` with `UNITY_BEGIN/RUN_TEST/UNITY_END`.
2. Register in `tests/CMakeLists.txt` with the matching helper:
   - C against `irr_shared_c` → `irr_add_unit_test(name unit/file.c)`
   - C++ against `irr_sim` → `irr_add_cpp_unit_test(name unit/file.cpp)`
   - controller C → `irr_add_controller_c_unit_test(name file lib)`
   - controller C++ → `irr_add_controller_cpp_unit_test` / `irr_add_wc_ccu_unit_test`
   - controller + simulator → `irr_add_controller_sim_unit_test(name file lib)`

C++ Unity tests use `extern "C" void setUp(void) {}` / `tearDown`; C tests use
plain `void setUp(void) {}`.

## 4. Adding an HTTP integration test

Use the loopback helpers (see `tests/integration/test_wc_api.c`): start a
`pthread` server thread that calls `irr_http_serve` per connection, then connect,
send a request and read until EOF (the server sets `Connection: close`). Register
with `irr_add_wc_api_integration_test` / `irr_add_sim_api_integration_test` /
`irr_add_concurrent_test`.

## 5. Adding an RTOS test

Create `tests/rtos/<name>.c` and register with `irr_add_rtos_test(name file)`.
Each test owns its own FreeRTOS scheduler run and ends it with
`vTaskEndScheduler()`. Host POSIX `configUSE_TIMERS=0` (timer daemon hang); use a
software heartbeat monitor for stall detection.

## 6. Authoring YAML scenarios

Scenario and fixture schemas are versioned (`schema: 1`) and parsed strictly
(unknown fields, duplicate IDs, bad references and units are rejected).

### Scenario (`scenarios/*.yaml`)

```yaml
schema: 1
id: SC-<unique-id>
config: <fixture-name>      # configs/<name>.yaml
seed: <uint64>
duration_ms: <int>
inputs:
  - at_ms: <int>
    observation: <name>     # must exist in fixture physical.observations
    set: <int>
assertions:
  - kind: always | never | eventually_within
    observation: <name>
    op: lt | le | eq | ge | gt
    value: <int>
    within_ms: <int>        # eventually_within only
```

### Config fixture (`configs/*.yaml`)

```yaml
schema: 1
name: <name>
topology:
  devices:  [ { id, role: wc|pc|vc|psu, serial, outlets? } ]
  networks: [ { id, type: pyramid|trunk, outlet, destinations: [ { id, plants } ] } ]
profiles:
  flow_ml_per_min: <double>
  dose_ml_per_plant: <double>
physical:
  observations:
    <name>: { value: <int>, unit: <unit> }
```

### Running a scenario

```sh
./build/host/bin/irrigation-sim scenarios/example_pass.yaml
./build/host/bin/irrigation-sim scenarios/example_pass.yaml --config-dir configs --workdir /tmp/run
```

Exit codes: `0` pass, `1` assertion failure, `2` schema/parse error. The report
is written to `<workdir>/<id>.json` and echoed to stdout.

## 7. Sanitizer

Run ASan+UBSan on everything except the RTOS suite:

```sh
cmake -S . -B build/sanitize -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize --parallel
ctest --test-dir build/sanitize -E 'rtos_' --output-on-failure --no-tests=error
```

## 8. Acceptance traceability

`build/reports/s20-traceability.md` maps the 96 scenario behaviors to their
implementing step and test, with VERIFIED/PARTIAL status and an explicit
outstanding-item list. Known limitations live in `docs/blocked-features.md`.
