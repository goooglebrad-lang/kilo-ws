# Testing

The test strategy is layered: Unity for C units, CTest orchestration, loopback
socket integration for the HTTP APIs, FreeRTOS POSIX tests for real-time, and a
headless YAML scenario runner for behavioral cases.

## 1. Suites and labels

| Label | Contents | Location |
| --- | --- | --- |
| `unit` | per-module C/C++ unit tests (SYS-T-015) | `tests/unit/test_<module>` |
| `integration` | loopback HTTP integration (WC-T-011) | `tests/integration/test_{wc_api,sim_api,simui_api,concurrent,wc_sim_bridge}` |
| `rtos` | FreeRTOS POSIX integration (SYS-T-013) | `tests/rtos/rtos_{smoke,progress,overflow,stall}` |
| `scenario` | file-driven YAML cases (drive the real PC/VC cores) (SIM-T-004) | `irrigation-sim` + `scenarios/sc*.yaml` |

Run everything:

```sh
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure --no-tests=error
```

Filter by label: `ctest --test-dir build/host -L integration --output-on-failure`.

## 2. Coverage map (test → behavior)

| Test | Covers |
| --- | --- |
| `test_units`, `test_time` | scaled arithmetic, two-clock contract (SYS-T-015, SYS-T-016) |
| `test_crc24`, `test_hash`, `test_codec`, `test_codec_json` | error detection, codec (COM-T-005, COM-T-006) |
| `test_link`, `test_transport`, `test_discovery`, `test_wire_budget`, `test_bus_service`, `test_node_identity`, `test_pc_status_poll` | bus/framing/discovery (COM-T-005, COM-T-007, COM-T-009) |
| `test_media`, `test_record`, `test_config_store`, `test_revision`, `test_append_log` | storage commit/recovery (FLS-T-001, FLS-T-002) |
| `test_history`, `test_query`, `test_persist`, `test_update` | durable history/query/update (FLS-T-008) |
| `test_scheduler`, `test_moisture`, `test_standalone` | recurrence (incl. monthly), moisture, standalone (WC-T-002, PC-F-002) |
| `test_maintenance`, `test_calibration`, `test_local_ui` | fill/blow-out, calibration, local UI (WC-F-006, SYS-T-008, SYS-T-007) |
| `test_pc`, `test_vc`, `test_psu`, `test_wc_coordinator`, `test_check_coordinator` | role controllers (PC-T-004, VC-T-001, WC-T-007) |
| `test_engine`, `test_config`, `test_scenario`, `test_physics`, `test_telemetry` | simulator harness (SIM-T-005, SIM-T-006, SIM-F-002) |
| `test_json`, `test_http` | JSON parser, HTTP server core (COM-T-012) |
| `test_wc_api`, `test_sim_api`, `test_concurrent` | loopback HTTP APIs (incl. concurrent) (WC-T-011, SIM-F-001) |
| `test_rs485_driver_faults` | RX overrun/resync, DE turnaround, teardrop, ADC latency (FLT-T-003) |
| `test_comm_load` (`test_check_coordinator` + `test_wc_api`) | bus-budget PASS at 115200 and FAIL at 2400 (COM-T-011) |
| `test_webui_serve` | minified dist tree, gzip serving, traversal guard (UI-T-003) |
| `test_provisioning` | credential round-trip, invalid SSID, AP/connected/fault status |
| `test_sd_history` | large-ring wrap/eviction, torn write, SD-removal gaps, file round-trip (FLS-T-011) |
| `test_wc_persist` | settings + zone persistence, torn-slot recovery, seed fallback (FLS-T-012, WC-T-012) |
| `rtos_*` | FreeRTOS real-time integration (SYS-T-013) |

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

There are two kinds of scenario:

- **Timeline scenarios** (no `actions`): the runner builds a static observation
  timeline from the fixture's `physical.observations` plus `inputs`, and checks
  `assertions`. These are harness demonstrations only.
- **Runtime scenarios** (with `actions`): the runner instantiates the *real*
  `irr_pc_t` / `irr_vc_t` controller cores and the hydraulic world model, applies
  the timed `actions`, and steps the system 1 ms at a time. Assertions reference
  controller/world **observations** below. This is how behavioral acceptance
  cases are expressed.

### Runtime observations

| Group | Names |
| --- | --- |
| `pc.` (PC-T-004) | `state`, `fault`, `pump_on`, `valve_open`, `pump_sel`, `dose_ul`, `dose_pulses`, `lifetime_pulses`, `lifetime_ul`, `dose_complete`, `stop_verified`, `resource_locked`, `needs_manual_intervention`, `fault_latched`, `terminal_stopped` |
| `vc.<id>.` (VC-T-001) | `state`, `fault`, `valve_energized`, `valve_open`, `lease_active`, `lease_expiry_us`, `mechanical_open`, `mechanical_mismatch`, `cycles_this_boot` |
| `wc.` (WC-T-007/WC-T-008) | `phase`, `active`, `done`, `aborted`, `volume`, `pc_start_commands`, `pc_stop_commands`, `vc_open_commands`, `vc_renew_commands`, `commands_dropped`, `pc_feedback_available`, `vc_feedback_available` |
| `sched.` (WC-F-003) | `due`, `missed_count`, `occ_epoch`, `window_close`, `last_claimed` |
| `moist.` (WC-T-002) | `state`, `dose_now`, `reserved_ul`, `doses_today` |
| `sa.` (PC-F-002) | `mode`, `valid`, `enabled`, `count`, `delivery_active`, `mode_rejected` |
| `maint.` (WC-F-006) | `op`, `available_ul`, `commissioned_ul`, `lifetime_consumed_ul`, `op_applied_ul`, `empty_tank`, `ready_for_power_off`, `pump_cycles`, `valve_cycles`, `pump_runtime_s`, `lifetime_volume_ul` |
| `cal.` (SYS-T-008) | `dry_permille`, `wet_permille`, `max_pressure_pa`, `dose_ul`, `revision`, `rejected` |
| `ui.` (SYS-T-007) | `fault`, `acknowledged`, `inhibited`, `led`, `running`, `ready`, `provisioning` |
| `boot.` (WC-T-009) | `ready`, `count`, `finalized`, `pass_count`, `fail_count`, `degraded_count` |
| `check.` (WC-T-009) | `status`, `running`, `planned`, `results`, `pass_count`, `skipped_count`, `unsupported_count`, `busy_rejected` |
| `psu.` (WC-T-005) | `source`, `fault`, `indicator`, `ccu_boot_enable`, `rail0`, `rail1`, `rail2`, `rail3` |
| `store.` (FLS-T-002) | `last_commit`, `active_slot`, `recovered`, `commit_result` |
| `disc.` (COM-T-007) | `status`, `assigned`, `duplicate_count` |
| `lease.` (VC-T-001) | `last_lease_id`, `have_lease`, `renew_count`, `duplicate_renew` |
| `link.` (COM-T-005) | `state`, `rx_result`, `stats_stale`, `stats_duplicate` |
| `frame.` (COM-T-005) | `pack_status`, `unpack_status`, `is_for` |
| `hist.` (FLS-T-008) | `count`, `capacity`, `evicted`, `gaps`, `next_seq` |
| `update.` (SYS-T-012) | `state`, `received`, `in_progress`, `role`, `role_updatable` |
| `query.` (FLS-T-008) | `buckets`, `count`, `min`, `max`, `gaps`, `uncertain`, `range_count`, `next_cursor`, `first_value`, `last_value` |
| `comm.` (WC-T-007) | `count`, `result`, `topology_valid`, `serial`, `role`, `destination`, `armed`, `revision`, `lifetime_volume`, `lifetime_cycles` |
| `sup.` | `permit_result` |
| `rev.` (FLS-T-002) | `revision`, `armed`, `commit_result`, `reconciled` |
| `loop.` (WC-T-008) | `entry_count`, `schedules_claimed`, `doses_released` |
| `world.` (SIM-T-006) | `tank_ml`, `outflow_ul`, `pulses` |

State/fault values are the controller enum ints (e.g. PC `state`: 0 OFF, 1 IDLE,
2 PRIMING, 3 DELIVERING, 4 COASTING, 5 STOPPED, 6 FAULT). WC `phase`: 0 Idle,
1 PrepareVc, 2 AwaitVcAck, 3 StartPc, 4 Delivering, 5 StopRequested, 6 Isolating,
7 Done, 8 Aborted.

`wc.link` masks both direct-core feedback/ACKs and coordinator commands for the
disconnected device. Local PC/VC cores still step and enforce permits/leases;
reconnect does not replay a request. Command counters count commands reaching
the corresponding core, not accepted commands or wire frames. `commands_dropped`
counts commands actually emitted toward a down link and may remain zero when
the coordinator avoids sending them. Feedback availability describes the harness
path, not physical closure or a qualified wire transaction.

`test_scenario` covers active-VC loss with PC reachable, PC-link loss with local
permit expiry, and runtime reinitialization of link/counter evidence. SC074 requests
1,000,000 uL, proves active/pump-on by 900 ms, loses VC at 1000 ms, and reconnects
at 14000 ms, after the roughly 12.5-second local lease, finishing at 17000 ms.
It checks abort, reachable-PC stopping, final VC de-energization,
exactly one PC START and VC OPEN, and no VC renewal/restart. The unit test also
checks masked feedback and unchanged lease expiry during loss. These are headless
direct-core harness regressions, not wire-timing or mechanical/hydraulic proof.

### Actions (each has `at_ms`)

| `type` | Fields | Effect |
| --- | --- | --- |
| `pc.start` | `valve`, `volume_ul`, `deadline_us`, `permit_us` | start a delivery order (`*_us` are relative to `at_ms`) |
| `pc.stop` / `pc.reset` | — | terminal stop / re-arm to IDLE |
| `pc.renew` | `renew_us` | extend the permit (`renew_us` relative to `at_ms`) |
| `vc.command` | `vc`, `cmd` (`open`/`close`/`renew`/`stop`/`identify`), `arg_us` | addressed VC command (`arg_us` = lease) |
| `vc.reset` | `vc` | re-arm a VC from FAULT |
| `fault.inject` / `fault.clear` | `scope` (`electrical`/`hydraulic`/`communication`/`storage`), `id` | world fault injection |
| `set` | `signal`, `value` | override a discrete input signal (see below) |
| `world.add_water` | `ml` | refill the tank |
| `wc.enqueue` | `destination`, `vc`, `pc`, `valve`, `volume_ul`, `deadline_us`, `permit_us` | enqueue a WC delivery request |
| `wc.link` | `device`, `up` | set a device link up (`1`) / down (`0`) |
| `wc.abort` | — | manual WC delivery abort |
| `wc.inhibit` | `destination` | inhibit a destination (uncertain isolation) |
| `clock.set` | `epoch` | set the virtual calendar clock (UTC epoch s) |
| `clock.advance` | `seconds` | advance the calendar clock by seconds |
| `sched.init` | `recur` (`daily`/`weekly`/`n_days`), `hour`, `minute`, `window_minutes`, `weekday_mask?`, `n_days?`, `anchor_epoch?` | initialize the recurrence scheduler |
| `sched.claim` | — | claim the currently-due occurrence |
| `sched.advance` | — | advance the scheduler, counting missed occurrences |
| `moist.init` | `volume_ul`, `daily_cap_ul`, `dry_threshold`, `wet_threshold`, `soak_minutes` | initialize the moisture campaign |
| `moist.reading` | `reading`, `quality?` (2 valid/1 stale/0 invalid) | set the soil moisture reading |
| `moist.window` | `window` (1 open / 0 closed) | open/close the watering window |
| `moist.record` | — | record a released dose (uses the last `dose_now` volume) |
| `clock.valid` | `value` | set the RTC validity flag (0 invalid, 1 valid) |
| `sa.load` | `recur`, `hour`, `minute`, `window_minutes`, `volume_ul`, `weekday_mask?`, `n_days?`, `anchor_epoch?` | load a single-entry standalone program |
| `sa.readback` | `match?` (1 match / 0 mismatch) | read-back verify the loaded program |
| `sa.enable` / `sa.disable` | — | enable/disable standalone authority |
| `sa.mode` | `mode` (`slave`/`auto`/`test`) | change AUTO/SLAVE/TEST mode |
| `sa.delivery` | `active` (1/0) | mark delivery started/stopped |
| `maint.init` | `capacity_ul` | initialize maintenance state |
| `maint.set_available` | `volume_ul` | set the available tank volume (initial state) |
| `maint.begin` | `op` (`fill`/`blowout`), `limit_ul` | begin a bounded fill/blow-out |
| `maint.apply` | `volume_ul` | apply a bounded volume |
| `maint.end` | — | end the maintenance operation |
| `maint.refill` | `volume_ul` | tank refill (reconcile + clear empty fault) |
| `maint.record` | `volume_ul` | record consumed water |
| `maint.seed` | `pump_cycles`, `valve_cycles`, `pump_runtime_s`, `lifetime_volume_ul` | seed service counters |
| `maint.reset_counters` | `cycles?`, `runtime?` | selected service-counter reset |
| `maint.poweroff` | `stop?`, `flush?` | ready-for-power-off |
| `maint.set_empty` | `value` | set the empty-tank fault flag |
| `sched.restore` | `epoch` | restore a persisted scheduler claim (reboot) |
| `moist.restore` | `reserved_ul`, `day_index`, `state`, `soak_epoch`, `doses` | restore durable moisture state (reboot) |
| `cal.init` | — | initialize calibration setpoints |
| `cal.set` | `field` (`dry`/`wet`/`max_pressure`/`dose`), `value` | apply a validated calibration edit |
| `ui.init` | — | initialize local UI state |
| `ui.fault` | `value` | report the physical fault condition |
| `ui.ack` | — | acknowledge the fault |
| `ui.set` | `field` (`running`/`ready`/`provisioning`/`wifi_connected`/`url_available`), `value` | set a local UI flag |
| `boot.add` | `id`, `deadline_us`, `dependency?`, `blocking?` | add a boot integrity check |
| `boot.start` | — | start boot integrity |
| `boot.record` | `id`, `pass` | record a boot check result |
| `boot.finalize` | — | finalize boot integrity (resolve timeouts/dependencies) |
| `check.start` | `plan` (comma-separated ids) | start a manual check-run |
| `check.record` | `id`, `pass`, `skipped?`, `supported?` | record a check-run result |
| `check.cancel` | — | request check-run cancellation |
| `check.verify` | — | verify outputs stopped (release ownership) |
| `check.incomplete` | — | mark the running run incomplete (reboot) |
| `store.init` | — | initialize the two-slot config store (FRAM) |
| `store.commit` | `value` (version) | commit a config generation |
| `store.recover` | — | recover the last valid generation |
| `store.fault` | `field` (`tear_write_after`/`fail_erase_off`/`fail_write_off`), `value` | inject a media fault |
| `store.corrupt` | — | corrupt both config slots |
| `disc.add` | `value` (serial) | add a device to discovery |
| `disc.assign` | — | run serial-based address assignment |
| `lease.init` | — | initialize the idempotent lease |
| `lease.renew` | `value` (lease id) | renew the lease |
| `link.init` | — | initialize the link supervisor |
| `link.request` | `value` (terminal 0/1) | issue a link request |
| `link.accept` | `session`, `seq` | accept an incoming response |
| `link.new_session` | — | bump the session (reboot/rekey) |
| `frame.pack` | `dst`, `src`, `session`, `seq` | pack a link frame |
| `frame.unpack` | — | unpack the stored frame |
| `frame.corrupt` | `value` (byte offset) | corrupt a byte of the stored frame |
| `frame.truncate` | `value` (length) | truncate the stored frame |
| `frame.is_for` | `value` (addr) | test address match |
| `hist.init` | `capacity_ul` (ring slots) | initialize the bounded ring history |
| `hist.append` | `channel`, `flags`, `ts_epoch`, `value` | append a sample (assigns next seq) |
| `hist.recover` | — | recover the ring from the medium |
| `hist.fault` | `field` (`tear_write_after`/`fail_write_off`/`fail_read_off`), `value` (offset) | inject a media fault |
| `update.init` | `role`, `updatable` | initialize the update workflow |
| `update.maintenance` | `value` (held) | declare maintenance ownership |
| `update.begin` | `role`, `version`, `length`, `hash` | begin a chunked image transfer |
| `update.chunk` | `len`, `value` (byte pattern seed) | stage the next chunk |
| `update.finalize` | — | verify length + content hash |
| `update.activate` | — | commit activation |
| `update.reject` | — | discard the staged image |
| `update.recover` | — | reload durable progress |
| `update.fault` | `field` (`tear_write_after`/`fail_write_off`), `value` (offset) | inject a media fault |
| `query.aggregate` | `channel` (255 = any), `start_epoch`, `end_epoch`, `bucket_sec` | bucket aggregation over the ring |
| `query.range` | `channel`, `start_epoch`, `end_epoch`, `out_len`, `cursor` | cursor-paginated range query |
| `comm.add` | `serial`, `role` (0 PC/1 VC/2 PSU/3 CCU), `address` | add a device |
| `comm.bind` | `serial`, `destination` | bind a serial to a destination |
| `comm.replace` | `old_serial`, `new_serial`, `address` | replace a serial (preserves history) |
| `comm.arm` / `comm.disarm` | `serial` | arm / disarm |
| `comm.find` | `serial` | select a device for observation |
| `comm.validate` | — | validate topology |
| `comm.seed` | `serial`, `lifetime_volume_ul`, `lifetime_cycles` | seed lifetime counters |
| `sup.link` | `serial`, `up` | set device link up/down |
| `sup.lease` | `serial`, `expiry_us` | set device lease expiry |
| `sup.permit` | `serial`, `pc_permit_us`, `margin_us` | test the permit inequality |
| `rev.init` | — | initialize revision staging |
| `rev.stage` | `version` (revision), `updatable` (armed) | stage a revision |
| `rev.commit` | — | commit + reconcile |
| `rev.unarm` | — | safe unarmed fallback |
| `rev.fault` | `field` (`tear_write_after`/`fail_write_off`), `value` (offset) | inject a media fault |
| `loop.init` | — | enable the end-to-end watering loop |
| `loop.add` | `destination`, `vc`, `pc`, `volume_ul`, `deadline_us`, `permit_us`, `schedule_enabled`, `recur`/`hour`/`minute`/`window_minutes`, `moisture_enabled`, `dose_ul`/`dry_threshold`/`wet_threshold`/`soak_minutes`/`daily_cap_ul` | add a schedule/moisture plan entry |
| `loop.manual` | `destination`, `vc`, `pc`, `volume_ul`, `deadline_us`, `permit_us` | manual one-shot delivery |

`set` signals: `pressure_in_pa`, `pressure_out_pa`, `flow_lps`, `tank_level`,
`enclosure_wet`, `main_pump_failed`, `reserve_pump_failed`,
`reserve_pump_installed`, `flow_sensor_ok`, `isolation_available`,
`isolation_verified`, `vc_open`, `valve_open_feedback`, `standalone_mode`,
per-VC `vc.<id>.<feedback_supported|open_feedback|closed_feedback|coil_ok|supply_ok|sensor_valid>`,
and per-PSU `psu.<mains_present|ccu_heartbeat|battery_mv|temp_mc|shutdown_requested|update_in_progress|pc_externally_powered|rail_quality|temp_quality|battery_quality>`.

### Scenario (`scenarios/*.yaml`)

```yaml
schema: 1
id: SC-<unique-id>
config: <fixture-name>      # configs/<name>.yaml
seed: <uint64>
duration_ms: <int>
actions:
  - at_ms: 0
    type: pc.start
    valve: 0
    volume_ul: 50000
    deadline_us: 60000000
    permit_us: 60000000
  - at_ms: 1600
    type: set
    signal: main_pump_failed
    value: 1
assertions:
  - kind: always | never | eventually_within | finally
    observation: <name>
    op: lt | le | eq | ge | gt
    value: <int>
    within_ms: <int>        # eventually_within only
```

Assertion kinds: `always`/`never` hold across every sample, `eventually_within`
holds once before `within_ms`, and `finally` checks the value at the end of the
run.

#### Scenario header comment convention

Every `scenarios/sc*.yaml` begins with a structured `#` comment block (a YAML
comment, not part of the schema) so the scenario is understandable without
opening this document. The block is generated from the scenario's own fields and
kept in sync by hand when the scenario changes:

```yaml
# SC001 - Drop delivery ACK
#
# Summary: <what behavior the scenario verifies>
# Setup: fixture `<config>`, seed <seed>, duration <duration_ms> ms.
#
# Stimulus:
#   at <at_ms> ms: <type> (<key>=<value>, ...)
#
# Expectation:
#   <kind>: <observation> <op> <value> [within <within_ms> ms]
#
# Cross-reference: SC001; action/observation vocabulary in
# docs/TESTING.md section 6 (scenario authoring).
#
schema: 1
id: SC001
...
```

Rules:

- **Summary** — one sentence describing the verified behavior.
- **Setup** — the fixture (`config:`), seed and duration.
- **Stimulus** — each `actions` entry in plain language (what is injected and
  when), derived mechanically from `at_ms`, `type` and the remaining fields.
- **Expectation** — each `assertions` entry in plain language (`kind`,
  `observation`, `op`, `value`, `within_ms`).
- **Cross-reference** — the scenario `id` plus the vocabulary section below;
  add the corresponding requirement (`GR-*`) or audit finding (`F*`) when one
  applies.

Only the leading comment block is generated/changed; the YAML body (`schema`,
`id`, `config`, `seed`, `duration_ms`, `actions`, `assertions`) is the source of
truth and must not be edited by tooling.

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
  ul_per_pulse: <double>     # optional; default 500
  prime_ms: <double>         # optional; default 1500
  coast_ms: <double>         # optional; default 1000
physical:
  observations:
    <name>: { value: <int>, unit: <unit> }
```

### Running a scenario

```sh
./build/host/bin/irrigation-sim scenarios/example_pass.yaml
./build/host/bin/irrigation-sim scenarios/sc028-reserve-once.yaml --config-dir configs --workdir /tmp/run
ctest --test-dir build/host -L scenario --output-on-failure   # all scenario cases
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

## 8. Acceptance traceability (SIM-T-004)

### Current Three-Feature Regressions (2026-12-03)

- Link-loss isolation: `tests/unit/test_scenario.cpp` tests
  `test_active_vc_loss_masks_feedback_keeps_close_unconfirmed_and_never_restarts`,
  `test_pc_loss_masks_feedback_and_local_permit_expires_without_remote_stop` and
  `test_runtime_reinit_resets_link_and_command_evidence`; `scenarios/sc074-vc-loss.yaml`.
- Scalar pages: `tests/integration/test_wc_api.c` tests
  `test_history_pages_strict_queries`, `test_history_pages_exact_filtered_set`,
  `test_history_pages_content_pin_conflicts`, `test_history_pages_holes_and_unknown_evidence`,
  `test_history_pages_wrapped_max_pages` and `test_history_pages_output_is_already_pinned`.
  These cover strict selectors, exact paging, mutation/source/filter rejection,
  holes/unknown flags, wrap and serialization of an already verified page.
- Diagnostics lookup: `webui/tests/diagnostics.node.cjs` covers explicit GET-only
  authority/record/authority, wide IDs/quantities, typed absence versus failures,
  shared strict History validation/rendering, authority changes, invalidation,
  hidden/disposed follow-up suppression, bounded timeout and readiness independence.
  `webui/tests/history.node.cjs` covers the shared retained-evidence helpers.

Full current Werror219/219, ASan/UBSan215/215 (RTOS excluded), Node335/335
and clean Arm ELF4/4 passed. JUnit reports are `/tmp/kilo/paging-final-host.xml`
and `/tmp/kilo/paging-final-sanitize.xml`; firmware hash/totals are unchanged.
No native-browser, target-media/latency, wire-timing or physical qualification is
inferred from these source-level test references.

`build/reports/s20-traceability.md` maps the 96 scenario behaviors to their
implementing step and test, with VERIFIED/PARTIAL status and an explicit
outstanding-item list. Known limitations live in `docs/blocked-features.md`.
