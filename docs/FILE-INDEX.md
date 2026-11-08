# FILE-INDEX — fast navigation for agents and programmers

One entry per source file: its purpose and the public functions/types it exports.
Headers are the primary contract; `.c`/`.cpp` files implement them. This index
mirrors the repository layout and is kept in sync by hand — when you add a file,
add it here.

## Directory map

Every top-level folder with a one-line purpose. Detailed file-by-file entries
follow below.

| Directory | Purpose |
| --- | --- |
| `apps/` | Host executables (`sim_wc_server`, shared static-file serving) |
| `build/` | Generated build trees (`host`, `target`, `sanitize`, `docs`); not committed |
| `cmake/` | CMake helpers: warnings, Unity, target deps, firmware input hash, size gate/summary, Arm toolchain |
| `configs/` | YAML fixtures (`default`, `maximum`, `standalone`) and simulator topology JSON |
| `controllers/` | Role application logic — PC/VC (C11), WC CCU/PSU (C++17), WC API |
| `docs/` | As-built reference documents (architecture, modules, storage, API, testing, index) |
| `docs/doxygen/` | Doxygen configuration for generated API docs |
| `firmware/` | Cross-compiled target ELF definitions and linker regions |
| `hal/` | Hardware abstraction: host adapters, MCU startup/drivers, FreeRTOS configs |
| `plans/` | Planning and execution documents (canonical plan, gap/implementation plans) |
| `requirements/` | Numbered requirement tree (per-subsystem `functional.md`/`technical.md`, `README.md`, `TRACEABILITY.md`, `CHANGELOG.md`, `STATUS.md`) and source `input_documents/` |
| `scenarios/` | Behavioral test scenarios (`sc*.yaml`) and timeline examples |
| `shared/` | Portable C11 core: `comm`, `control`, `data`, `net` |
| `sim/` | Host-only C++17 simulator (engine, world, scenario, api) |
| `tests/` | Unit, integration and FreeRTOS RTOS tests |
| `third_party/` | Vendored dependencies (Unity, yaml-cpp, FreeRTOS, Pico SDK, STM32G0 LL) |
| `tools/` | Repository tooling (`minify.py` for the Web UI asset pipeline) |
| `webui/` | Product WC Web UI static assets |
| `testui/` | Simulator Web UI static assets |
| `.github/` | CI workflow (`ci.yml`) |
| `build/`, `.run/` | Generated/local runtime state (PID/log files); not committed |

Root helper scripts: `rebuild.sh` (host/target build), `rebuild.doc.sh` (Doxygen
docs), `start.sh` / `stop.sh` (merged WC + simulator server lifecycle).

## Top level

| File | Purpose |
| --- | --- |
| `CMakeLists.txt` | Top-level build: host/sanitizer build, cross-compile early-return into `firmware/` |
| `README.md` | Quick start, build/test/debug, scenario editing, manual execution |
| `docs/GUIDE.md` | Documentation hub: table of contents for `docs/` and `plans/` |
| `docs/implementing.md` | Step-by-step implementation record (S01–S39) with gates and evidence |
| `requirements/README.md` | Requirement tree index: numbering scheme, F/T rules, change process |
| `docs/ARCHITECTURE.md`, `docs/SYSTEM-DESIGN.md`, `docs/MODULES.md`, `docs/STORAGE.md`, `docs/BUILD.md`, `docs/API.md`, `docs/TESTING.md` | As-built reference documents (see `docs/GUIDE.md`) |
| `docs/capability-matrix.md`, `docs/resource-budgets.md`, `docs/memory-partitions.md`, `docs/blocked-features.md`, `docs/standalone-diagnostic-cli.md` | Hardware, budget, limitation and CLI registers |
| `plans/lan-listen-plan.md`, `plans/documentation-plan.md` | LAN bind-address option; the documentation-system plan |
| `rebuild.sh`, `rebuild.doc.sh`, `start.sh`, `stop.sh` | Build/test, Doxygen docs, and merged-server lifecycle scripts |

## `shared/comm/` — transport, codec, JSON, HTTP (C11, portable)

| File | Purpose | Key symbols |
| --- | --- | --- |
| `crc24.h/.c` | CRC-24/OpenPGP | `irr_crc24` |
| `hash.h/.c` | CRC-32 (IEEE) content hash, one-shot + streaming | `irr_hash_init/update/final`, `irr_crc32`, `irr_hash_selfcheck` |
| `codec.h/.c` | Versioned packed binary codec (v1) | `irr_msg_pack`, `irr_msg_unpack`, `irr_msg_payload_size`, `irr_msg_packed_size` |
| `codec_json.h/.c` | JSON codec for the message catalog (golden vectors) | `irr_msg_json_encode`, `irr_msg_json_decode` |
| `json.h/.c` | Bounded JSON writer + strict parser (no heap) | `irr_json_w_*` (writer), `irr_json_begin_object/array`, `irr_json_next_key`, `irr_json_read_*`, `irr_json_skip_value` |
| `message.h` | Protocol message catalog (v1): `IRR_MSG_PING`, `IRR_MSG_TELEMETRY`, discovery `HELLO_ACK`, VC `OPEN/CLOSE/STATUS*`, PC `PC_START/PC_STOP/PC_RENEW/PC_STATUS*` | `irr_msg_t`, `irr_msg_type_t`, `irr_dev_role_t`, `irr_msg_hello_ack_t` |
| `link.h/.c` | Framed point-to-point link, sessions, dedup, leases | `irr_link_*`, `irr_link_frame_*`, `irr_lease_init/renew`, `irr_link_selfcheck` (hal) |
| `transport.h/.c` | Virtual bus (in-memory) with corruption injection | `irr_bus_*` |
| `stream_parser.h/.c` | Incremental byte-stream framer (idle-gap delimiter, resync) | `irr_stream_parser_init/feed/tick` |
| `node_runtime.h/.c` | Portable node command loop (RX→parse→address filter→apply→encode→TX) | `irr_node_init/tick`, `irr_node_apply_fn` |
| `master_runtime.h/.c` | Portable master command loop (encode/queue + decode responses) | `irr_master_init/send/send_msg/receive` |
| `bus_byte_link.h/.c` | `irr_byte_link_t` over the virtual `irr_bus_t` (host/sim) | `irr_bus_byte_link_init` |
| `discovery.h/.c` | Bus discovery + address assignment | `irr_discovery_assign` |
| `bus_service.h/.c` | Portable master-side bus service: one outstanding unicast transaction, class priority, bounded waits/retries, exact session/sequence/type correlation | `irr_bus_service_*` |
| `node_identity.h/.c` | Per-node RS-485 identity (serial + role + address) persisted in local flash | `irr_node_identity_*` |
| `pc_status_poll.h/.c` | Bounded PC_STATUS polling scheduler (one outstanding poll, session/sequence-correlated) | `irr_pc_status_poll_*` |
| `wire_budget.h/.c` | Wire byte-budget computation | `irr_wire_budget_compute` |
| `cli.h` | Standalone diagnostic CLI (header only) | — |

## `shared/data/` — durable storage stack (C11, portable)

| File | Purpose | Key symbols |
| --- | --- | --- |
| `media.h/.c` | Array media model + callback backend ports, bounds/alignment, sync and fault injection | `irr_media_init`, `irr_media_init_backend`, `irr_media_read/write/erase/sync`, `irr_media_ops_t`, `irr_fault_injector_t` |
| `record.h/.c` | Explicit record encoding (magic/version/len/CRC24) | `irr_record_encode/decode`, `irr_record_encoded_size` |
| `config_store.h/.c` | Two-slot torn-safe config commit | `irr_config_store_init/recover/commit/load` |
| `config_service.h/.c` | GP-09 bounded typed config owner with required CAS, service IDs, disarmed recovery and explicit staging; product routing pending | `irr_config_service_init/recover/upsert/delete/snapshot`, `irr_config_zone_t`, `irr_config_snapshot_t` |
| `layout_manifest.h/.c` | GP-10 immutable redundant region manifest with CAS refresh, hard incompatible fencing and explicit EMPTY provisioning | `irr_layout_store_init/recover/provision/refresh/find/readiness`, `irr_layout_region_t`, `irr_layout_snapshot_t` |
| `media_region.h/.c` | GP-10 bounded borrowed view of one verified manifest region; pins generation/epoch/media identity and preserves storage physics | `irr_media_region_init/bind/valid/close` |
| `revision.h/.c` | Config revision staging + unarmed fallback | `irr_revision_*` |
| `append_log.h/.c` | Bounded linear append log | `irr_append_log_init/recover/append/read` |
| `operation_store.h/.c` | Required identity/run guard, explicit provisioning, v2/v3 lifecycle and retained-history uncertainty; replay never restores ordinary authority | `irr_operation_store_require_identity/require_run_guard/provision_empty/open_run_guard/suspend_run`, `irr_operation_store_control_suspended`, lifecycle APIs |
| `clock_store.h/.c` | GP-06 bounded journal checkpoints; durable context recovery never restores synchronized wall time | `irr_clock_store_init/recover/save`, `IRR_CLOCK_STORE_RECORD_SIZE` |
| `storage.h/.c` | Fixed-record in-memory store (S05 probe) | `irr_storage_*` |
| `history.h/.c` | Bounded ring telemetry/event/watering store with gaps/eviction | `irr_history_*` |
| `query.h/.c` | Raw range/cursor + bucket aggregation queries | `irr_query_range`, `irr_query_aggregate`, `irr_query_bucket_mean` |
| `persist.h/.c` | Durable identity/water/counter snapshot | `irr_persist_*` |
| `update.h/.c` | Chunked staged-transfer update state machine | `irr_update_*` |

## `shared/control/` — control primitives (C11, portable)

| File | Purpose | Key symbols |
| --- | --- | --- |
| `time.h/.c` | Monotonic µs + calendar time, saturating arithmetic | `irr_time_add_us/between/compare/is_due`, `irr_time_us`, `irr_calendar_t` |
| `units.h/.c` | Checked scaled-unit arithmetic | `irr_mul_i64`, `irr_div_i64`, `irr_scaled_*`, `irr_sat_*`, `irr_in_range_i64`, `irr_clamp_i64` |
| `event.h/.c` | Event contract + deterministic total order | `irr_event_compare`, `irr_event_t` |
| `command.h/.c` | Bounded command queue | `irr_command_queue_*` |
| `zone.h/.c` | Stable zone/scope identity + physical-outlet binding (GP-03) | `irr_zone_id_t`, `irr_scope_t`, `irr_zone_identity_t`, `irr_zone_*_valid` |
| `operation.h/.c` | Operation identity/lifecycle contract + browser-safe 64-bit (GP-03) | `irr_operation_id_t`, `irr_operation_request_t`, `irr_operation_view_t`, `irr_operation_*_valid`, `irr_u64_decimal` |
| `budget.h/.c` | GP-12 bounded RAM tank/reservation/rolling-cap core; not yet connected to durable product admission | `irr_budget_t`, `irr_budget_reserve/dispatch/cancel/settle`, `irr_budget_reconcile_tank/advance/rebase` |
| `clock_authority.h/.c` | Clock authority: UTC, fixed offset, holdover/error, boot context and non-wrapping change generation (GP-06) | `irr_clock_authority_t`, `irr_clock_snapshot_t`, `irr_clock_snapshot`, `irr_clock_*` |
| `journal.h/.c` | Ordered record journal primitive: recovery/sync/readback barriers and corruption fences; operation-store integration remains open | `irr_journal_t`, `irr_journal_status_t`, `irr_journal_encode/decode`, `irr_journal_append`, `irr_journal_recover` |
| `quality.h` | Measurement quality/provenance/validity + typed measurement (header only) | `irr_quality_t`, `irr_measurement_source_t`, `irr_validity_t`, `irr_measurement_t`, `irr_telemetry_t` |
| `scheduler.h/.c` | Shared bounded recurrence preview/execution + civil/epoch conversion | `irr_recurrence_valid`, `irr_scheduler_next/due`, `irr_calendar_to_epoch`, `irr_epoch_to_calendar`, `irr_recur_*`, `irr_scheduler_*` |
| `moisture.h/.c` | Fresh post-warmup/soak sampling, independent daily/campaign bounds and explicit rearm; bootstrap recovery preserves restrictions; durable owner integration open | `irr_moisture_reconfigure/rearm/restore`, `irr_moisture_recovery_t`, `irr_moisture_*` |
| `standalone.h/.c` | Standalone PC program authority | `irr_standalone_*` |
| `maintenance.h/.c` | Fill/blow-out/refill/counters/ready-for-power-off | `irr_maint_*`, `irr_tank_refill`, `irr_maint_reset_counters`, `irr_maint_ready_poweroff` |
| `calibration.h/.c` | Validated setpoint edits | `irr_calibration_init/set`, `irr_cal_field_t` |
| `local_ui.h/.c` | Fault/ack state + LED priority | `irr_local_ui_*`, `irr_led_pattern_t` |

## `shared/net/` — HTTP (C11, transport-agnostic)

| File | Purpose | Key symbols |
| --- | --- | --- |
| `http.h/.c` | Bounded fixed-route HTTP with strict framing, mutation-origin/media rejection and explicit-span chunked/SSE output; not full GP-26 security/I/O | `irr_http_serve`, `irr_http_respond`, `irr_http_respond_json`, `irr_http_sse_begin/send/end`, `irr_http_stream_t`, `irr_http_route_t` |

## `controllers/` — role application logic

| File | Purpose | Key symbols |
| --- | --- | --- |
| `pc/pc_controller.h/.c` | PC arbiter + protections (C11): pump selection, dose meters, fault lattice | `irr_pc_config_default/init/step/reset`, `irr_pc_*` |
| `pc/pc_node.h/.c` | PC dispatch binding for the node runtime (HELLO/PC_START/PC_STOP/PC_RENEW/PC_STATUS) | `irr_pc_node_apply`, `irr_pc_node_ctx_t` |
| `vc/vc_controller.h/.c` | VC valve lease + diagnostics (C11) | `irr_vc_config_default/init/boot/reset/command/step`, `irr_vc_identity_*` |
| `vc/vc_node.h/.c` | VC dispatch binding for the node runtime (HELLO/OPEN/CLOSE/STATUS) | `irr_vc_node_apply`, `irr_vc_node_ctx_t` |
| `wc/psu/psu_controller.h/.cpp` | PSU rail sequencing + battery policy (C++17) | `irr::psu::PsuController`, `irr_psu_selfcheck` |
| `wc/ccu/wc_coordinator.h/.cpp` | Commissioned zone binding and delivery coordinator; durable tuple/window revalidation and necessary queue/deadline/stop capacity (C++17) | `irr::wc::CommissioningCoordinator`, `ZoneBinding`, `bindZone`, `DeviceSupervisor`, `WateringCoordinator`, `irr_wc_coordinator_selfcheck` |
| `wc/ccu/check_coordinator.h/.cpp` | Boot-integrity + check-run coordinator (C++17) | `irr::wc::BootIntegrityCoordinator`, `CheckRunCoordinator`, `irr_check_coordinator_selfcheck` |
| `wc/ccu/check_run_c_api.h/.cpp` | extern "C" bridge over `CheckRunCoordinator` | `irr_ccu_checkrun_*` |
| `wc/ccu/watering_loop.h/.cpp` | Exclusive policy loop, explicit soil binding, retained terminal/hold evidence and admission suspension; shared recurrence preview | `irr::wc::WateringLoop`, `moistureState`, `reconfigureMoisture`, `rearmMoisture`, `setAutomaticAdmissionEnabled`, `nextScheduledOccurrence`, `trackPending`, `manualDeliver` |
| `wc/ccu/ccu_runtime.h/.cpp` | CCU owner, journal/readiness gates, retained-target recovery and optional durable clock context; correlated C command/event bridge | `irr::wc::CcuRuntime`, `configureClockStore`, `clockSnapshot`, `irr_ccu_runtime_note_reset/clock_snapshot/configure_clock_store`, `irr_ccu_runtime_tick`, `irr_ccu_order_t` |
| `wc/api/wc_api.h/.c` | `/api/v1` WC route handlers + optional host-only world-source seam (world + topology + watering status) | `irr_wc_api_init`, `irr_wc_api_routes`, `irr_wc_api_append_telemetry`, `irr_wc_api_append_watering`, `irr_wc_api_get_watering_cfg`, `irr_wc_api_set_world_source`, `irr_wc_api_persist_load/save`, `irr_wc_topology_t`, `irr_wc_vc_t`, `irr_wc_pc_t`, `irr_wc_net_vc_t`, `irr_wc_watering_status_t`, `irr_wc_watering_cfg_t` |
| `pc/main.c`, `vc/main.c` | Target mains: self-checks, then poll `irr_node_tick` + `irr_pc/vc_step` when a UART driver is present (weak `irr_platform_uart_driver`) | `main` |
| `wc/psu/main.c`, `wc/ccu/main.c` | Target `main` skeletons calling self-checks | `main` |

## `sim/` — host-only simulator (C++17)

| File | Purpose | Key symbols |
| --- | --- | --- |
| `core/engine.h/.c` | Deterministic event engine (C) | `irr_engine_*` |
| `world/fault.h/.cpp` | Scoped fault injection | `irr::FaultInjector`, `FaultScope` |
| `world/system.h/.cpp` | Closed hydraulic path (tank→pump→valve→meter) | `irr::HydraulicSystem` |
| `world/{tank,pump,valve,flow_meter,soil,sensors,pipe}.{h,cpp}` | Physical sub-models | each class's `init/step` |
| `world/recorder.h/.cpp` | Frame recording + integral diagnostics | `irr::Recorder` |
| `world/topology.h/.cpp` | Configurable device topology (WC/PC/lines/VCs) + defaults + unique VC serials | `irr::SimTopology`, `makeDefaultTopology`, `findLine`, `findVc`, `addVc`, `removeVc`, `nextVcSerial` |
| `world/environment.h/.cpp` | Hydraulic pressure-propagation pass | `irr::SimEnvironment::propagate` |
| `world/topology_io.h/.cpp` | Topology JSON (de)serialization + fixture file I/O | `irr::serializeTopology`, `deserializeTopology`, `loadTopologyFile`, `saveTopologyFile` |
| `world/wc_projection.h/.cpp` | Sim → WC host-model projection (capacity %/ml, water ml, pump/valves/degraded) | `irr::projectWcView` |
| `world/rs485_network.h/.cpp` | Simulated RS-485 bus and real node cores; source-correlated soil telemetry retains local capture time | `irr::Rs485Network` (`resync`, `step`, `applyOpen/Close`, `applyPcStart/Stop/Renew`, `pcFeedback`, `vcMoistureTelemetry/Pct`, `snapshot`) |
| `scenario/config.h/.cpp` | YAML config fixture schema | `irr::parseConfig`, `irr::Config` |
| `scenario/scenario.h/.cpp` | YAML scenario schema | `irr::parseScenario`, `irr::Scenario` |
| `scenario/runner.h/.cpp` | Headless assertion evaluator | `irr::runScenario`, `irr::RunResult` |
| `scenario/runtime.h/.cpp` | `ScenarioRuntime`: instantiates real PC/VC/WC controllers + world, applies actions, steps 1 ms, records observations | `irr::ScenarioRuntime` |
| `scenario/main.cpp` | `irrigation-sim` CLI | `main` |
| `scenario/yaml_util.h/.cpp` | Strict YAML helpers | — |
| `api/sim_api.h/.cpp` | Host-only simulator `/api/v1` routes + sim↔WC bridge accessors + WateringLoop runtime | `irr_sim_api_init/tick/routes`, `irr_sim_api_set_fixture_path`, `irr_sim_api_world_read/set_pump/set_valve`, `irr_sim_api_world_read_topology`, `irr_sim_api_world_read_watering_status`, `irr_sim_api_set_watering_cfg_source` |

## `testui/` — simulator Web UI (static, no build step)

| File | Purpose |
| --- | --- |
| `index.html` | Two-panel shell: header/toolbar, device-tree `<aside>`, properties `<main>` |
| `style.css` | Two-column layout, tree indentation, form styling |
| `js/api.js` | `API` base + `getJson`/`postJson`/`setStatus`/`report` |
| `js/tree.js` | Device-tree render, selection, expand/collapse, VC add/remove |
| `js/properties.js` | Per-object property forms (WC/PC/line/VC) + mutation wiring |
| `js/app.js` | Boot, toolbar (pause/step/reset/speed, physical_sim, save/load, scenario) + polling |

## `webui/` — product WC Web UI (static, no build step)

| File | Purpose |
| --- | --- |
| `index.html` | Single-page hash router shell (Dashboard/Control/Diagnostics/Configuration/History) |
| `style.css` | Layout + status/network online/offline classes |
| `js/api.js` | `API` base + `getJson`/`postJson`/`getText`/`errorText` |
| `js/i18n.js` | EN/RU string tables + `t()` lookup |
| `js/state.js` | `state` + `setState`/`subscribe` |
| `js/app.js` | Hash router + boot + SSE + footer clock |
| `js/components/status-card.js` | Uptime/battery/flow/tank capacity/fullness card |
| `js/components/vc-config.js` | Per-VC calibration/threshold editing |
| `js/sections/{dashboard,control,diagnostics,configuration,history}.js` | Section loaders + renderers (network/connection panel, sensor readings, maintenance, water usage) |
| `tests/boundary.spec.js` | Isolated browser regressions for credential preservation/clear, strict numeric inputs and monthly schedule preservation |
| `playwright.boundary.config.js` | Boundary-only browser configuration without product-server startup |

## `hal/`, `apps/`, `firmware/`

| File | Purpose |
| --- | --- |
| `hal/host/socket.h/.c` | POSIX TCP socket adapter (host only); configurable listener (`irr_socket_listen_addr`) + loopback connector |
| `hal/include/byte_link.h` | `irr_byte_link_t` byte-link seam (UART/RS-485 vs virtual bus) |
| `hal/include/uart_driver.h` | `irr_uart_driver_t` UART/RS-485 driver seam (DE, TX-busy, RX ring) |
| `hal/include/hal.h` | Portable HAL seam: clock (`irr_hal_now_us`) + beat interval |
| `hal/host/hal_host.{h,c}` | Host clock/timer impl (settable now, beat interval) |
| `hal/host/file_media.{h,c}` | File-backed `irr_media_t` (files instead of flash) |
| `hal/host/paged_file_media.{h,c}` | Bounded-memory descriptor-backed media with explicit create, exact-size reopen, fsync and journal recovery integration |
| `hal/host/sd_file_media.{h,c}` | File-backed large `IRR_MEDIA_SD` region for the long-term history ring |
| `hal/mcu/freertos/static_memory.c` | Static idle/timer TCB+stack hooks for the STM32G0 static-allocation targets |
| `hal/mcu/rp2350/uart_driver_pico.c` | Pico SDK RS-485 UART1 driver (GP8/GP9, DE GP7, IRQ RX ring) |
| `shared/control/provisioning.{h,c}` | Bounded WiFi credential state machine + URL/QR status |
| `apps/static_files.{h,c}` | Shared host static-file serving (gzip sibling + traversal guard) |
| `hal/host/freertos/FreeRTOSConfig.h` | Host POSIX FreeRTOS config (`configUSE_TIMERS=0`) |
| `hal/mcu/freertos/FreeRTOSConfig.h` | Target FreeRTOS config |
| `hal/mcu/uart_byte_link.h/.c` | `irr_byte_link_t` adapter over `irr_uart_driver_t` (portable) |
| `hal/mcu/stm32g0/uart_driver_stm32g0.c` | Polling LL USART RS-485 driver (pin-muxed PC/VC), strong `irr_platform_uart_driver` |
| `third_party/stm32g0/` | Vendored STM32G0 LL (USART/GPIO/RCC/DMA/PWR/UTILS) + CMSIS device/core headers |
| `hal/mcu/{stm32g0,rp2350}/startup_*.c` | Target startup vectors |
| `hal/mcu/mem.c`, `codec_exercise.h`, `link_exercise.h`, `node_exercise.h` | Skeleton self-check helpers (`irr_node_runtime_selfcheck`) |
| `apps/sim_wc_server.cpp` | Merged WC (8080) + simulator (8081) HTTP server, single-threaded `select()` loop; `--bind <addr>` listener |
| `firmware/CMakeLists.txt` | Four target ELF definitions + linker regions |

## `tests/`

| Directory | Contents |
| --- | --- |
| `tests/unit/` | One C/C++ unit test per module (`test_<module>`, incl. `test_watering_loop`, `test_simui_topology`, `test_simui_wc_projection`) |
| `tests/integration/` | Loopback HTTP tests (`test_wc_api`, `test_sim_api`, `test_simui_api`, `test_concurrent`, `test_wc_sim_bridge`, `test_dose_cycle`) |
| `tests/integration/test_webui_serve.c` | Byte-for-byte referenced asset checks for both UI trees, plain/gzip negotiation and bounded loopback listeners |
| `tests/unit/test_clock_store.c` | Clock checkpoint round trips, malformed records, byte-torn writes, bounded capacity and media faults |
| `tests/unit/test_config_service.c` | Typed config CAS/no-op, stable-ID holes, scope preparation, binding/volume rules and all framed torn-write positions |
| `tests/unit/test_config_apply.cpp` | Supported single-PC and explicit multi-PC/malformed/truncated topology refusal without partial watering plans |
| `tests/unit/test_wc_config_faults.c` | White-box legacy settings/zone sync/readback fault fences without production fault-control endpoints |
| `tests/unit/test_layout_manifest.c` | Manifest torn writes, malformed/conflicting copies, geometry, CAS/exhaustion, media identity and live incompatible-backup preservation |
| `tests/unit/test_media_region.c` | Region binding/bounds, storage physics and error propagation, refresh/recovery rebind, reopen/reinit and journal-bounds fences |
| `tests/rtos/` | FreeRTOS POSIX tests (`rtos_smoke`, `rtos_progress`, `rtos_overflow`, `rtos_stall`) |
| `tests/CMakeLists.txt` | Test registration + `irr_add_*_test` helpers |

## CMake helpers (in `cmake/`)

| File | Purpose |
| --- | --- |
| `cmake/warnings.cmake` | `irr_set_project_warnings`, `irr_set_strict_warnings`, `irr_maybe_warnings_as_errors` |
| `cmake/unity.cmake` | Unity test framework (v2.6.1) + `UNITY_INCLUDE_DOUBLE` |
| `cmake/deps_target.cmake` | FreeRTOS fetch + `irr_attach_freertos` (CM0/CM33 ports) |
| `cmake/firmware_inputs.cmake` | `irr_firmware_input_hash`: content hash of firmware sources, toolchain, build type, board |
| `cmake/firmware_build.cmake` | Hashes firmware inputs; skips the target tree when unchanged, otherwise configures and rebuilds it clean |
| `cmake/size_check.cmake` | Post-build RAM/FLASH gate; writes `*.size.json` with the input hash |
| `cmake/size_summary.cmake` | Verifies reports against `gate-manifest.cmake` and current ELFs; fails on stale/missing/inconsistent data |
| `cmake/toolchains/arm-none-eabi.cmake` | Target toolchain + `IRR_NEWLIB_INCLUDE`/`IRR_CXX_INCLUDE` |

## Self-check convention

Most portable modules export `int <module>_selfcheck(void)` returning `0` on
success. Target `main.c` files call them so `--gc-sections` retains the module and
the linker proves the whole module links. New modules should follow this pattern.
