# Remaining Implementation Plan

Scope: the not-yet-implemented items selected for execution. Each task is
self-contained enough for an implementer to pick up and finish: it lists the
verified current state, the exact files to touch, concrete steps, and the
verification gate. Each task maps to a requirement ID via
`requirements/TRACEABILITY.md`.

The item numbers below match the "not implemented" list. Items 4, 5, 13–21, 24
and 26 were not selected and are out of scope here.

---

## 0. Verified current state (important corrections)

Two selected items are already partially or fully implemented in the tree even
though the planning docs describe them as pending. The implementer must not
re-build what exists:

- **Item 1 (WebUI minify/gzip)** — already implemented end-to-end:
  - `webui/CMakeLists.txt` defines the `IRR_WEBUI_MINIFY` option (default ON
    except Debug) and the `webui_dist` custom target.
  - `tools/minify.py` is a working conservative HTML/CSS/JS minifier with
    `--gzip`.
  - `apps/CMakeLists.txt` compiles `IRR_WEBUI_DIR`/`IRR_TESTUI_DIR` from
    `IRR_WEBUI_DIST_DIR`/`IRR_TESTUI_DIST_DIR` and depends on `webui_dist`.
  - `apps/sim_wc_server.cpp` (lines 92–100) already serves a `<file>.gz`
    sibling with `Content-Encoding: gzip` when the client sends
    `Accept-Encoding: gzip`.
  The **remaining** work for item 1 is verification + a missing acceptance test
  + doc reconciliation (see Task 1).

- **Item 27 (missing plan file)** — the content of
  `plans/1793046562332-webui-update-plan.md` is inlined at the end of
  `plans/irrigation-system-plan.md` (lines 1536–2022, "# WebUI Update Plan").
  The file simply was never extracted. See Task 27.

---

## Suggested execution order and dependencies

| Order | Task | Depends on | Host/target |
| --- | --- | --- | --- |
| 1 | Task 27 (doc reconcile) | none | docs |
| 2 | Task 1 (WebUI minify acceptance) | none | host |
| 3 | Task 10 (monthly recurrence) | none | host + CCU |
| 4 | Task 11 (retype) | Task 10 (shared zone model) | host |
| 5 | Task 12 (zone persistence) | none | host |
| 6 | Task 9 (communication load test) | none | host |
| 7 | Task 8 (sim LL-driver fault models) | none | host |
| 8 | Task 25 (tank fullness from PC LEVEL) | Task 8/telemetry path | host |
| 9 | Task 3 (right-size buffers) | measurement only | target |
| 10 | Task 2 (FreeRTOS heap → static) | Task 3 | target |
| 11 | Task 6 (move work off small MCUs) | Tasks 2–3 | target |
| 12 | Task 23 (SD history + streaming export) | Task 12 (persistence pattern) | host (+CCU compile) |
| 13 | Task 22 (WiFi provisioning + local UI) | none (hardware-bound) | host + target |
| 14 | Task 7 (CCU Phase C: bus master + lwIP/HTTP + PSU UART + storage worker) | Tasks 2, 22 | target |

Host-only tasks are independent of the firmware toolchain and can proceed even
when `arm-none-eabi-gcc` is absent.

---

## Task 1 — WebUI minify/gzip: acceptance test + doc reconcile

**Current state (verified):** the whole pipeline already works. Do not rewrite
`tools/minify.py`, `webui/CMakeLists.txt` or the gzip serving in
`apps/sim_wc_server.cpp`.

**Goal:** close the acceptance gap the plan documents, and fix the stale plan
doc.

**Steps**

1. Add `tests/integration/test_webui_serve.c` (C, via
   `irr_add_wc_api_integration_test` or the existing static-serve harness in
   `tests/CMakeLists.txt`):
   - Build the server with `IRR_WEBUI_MINIFY=ON` (the default non-Debug path).
   - Assert the dist tree exists: `build/host/webui_dist/index.html`,
     `.../style.css`, `.../js/app.js`, plus `<file>.gz` siblings exist.
   - Assert a `GET /` returns 200 with `Content-Type: text/html; charset=utf-8`.
   - Assert `GET /` with `Accept-Encoding: gzip` returns
     `Content-Encoding: gzip` (reuse the loopback-socket harness pattern from
     `tests/integration/test_wc_api.c`).
   - Assert `GET /../secret` (path traversal) returns 404 (the `..` guard in
     `handle_static_dir`).
2. Add a Debug-mode check: when `IRR_WEBUI_MINIFY=OFF`, `IRR_WEBUI_DIR` points at
   the source tree and `GET /` serves the verbatim `webui/index.html`. Verify by
   running the test against a `-DCMAKE_BUILD_TYPE=Debug` build (or add a
   compile-time `#ifndef` branch that only asserts the dist-tree path).
3. Update `plans/webui-build-and-memory-plan.md` header: change "Status: plan
   only — no implementation yet" to "Status: implemented (S25 §2, minify
   pipeline + gzip serving); remaining: acceptance test + §3 memory work", and
   mark §1 and §2 as DONE in the body.
4. Update `README.md` "Manual execution" / "Build instructions" with one line
   noting `IRR_WEBUI_MINIFY` and the `webui_dist`/`testui_dist` output location.

**Verification**

```sh
cmake --preset sim && cmake --build --preset sim
ctest --test-dir build/host -R test_webui_serve --output-on-failure
# full suite still green
ctest --test-dir build/host --output-on-failure --no-tests=error
```

---

## Task 2 — Replace the FreeRTOS heap with static allocation (STM32G0)

**Current state (verified):**
- `firmware/CMakeLists.txt:95,114,129` pass `configTOTAL_HEAP_SIZE=4096` for
  `pc`, `wc_psu`, `vc`.
- `hal/mcu/freertos/FreeRTOSConfig.h` sets `configSUPPORT_STATIC_ALLOCATION 0`
  and `configSUPPORT_DYNAMIC_ALLOCATION 1`, `configUSE_TIMERS 1`.
- `controllers/pc/main.c:190`, `vc/main.c:140`, `wc/psu/main.c:83` each call
  `xTaskCreate(vApplicationTask, ..., 256, NULL, 1, NULL)` then
  `vTaskStartScheduler()`.
- The 4096-byte `ucHeap` in `heap_4.c` is the dominant RAM cost on these 8 KiB
  parts (S02/S25 numbers: ~4.5 KiB RAM used).

**Goal:** eliminate the dynamic heap on `pc`/`vc`/`wc_psu` so the ~4 KiB heap
reserve is freed. The CCU (RP2350) is **out of scope** for this task because
lwIP + cyw43 require a dynamic heap.

**Steps**

1. In `hal/mcu/freertos/FreeRTOSConfig.h`:
   - Set `configSUPPORT_STATIC_ALLOCATION 1`.
   - Set `configSUPPORT_DYNAMIC_ALLOCATION 0`.
   - Set `configTOTAL_HEAP_SIZE 0` (or leave the `#ifndef` default at 0).
2. In `firmware/CMakeLists.txt`, change the `heap_size` argument from `4096` to
   `0` for all three `irr_add_stm32g0_firmware(...)` calls (lines 95, 114, 129).
3. Provide the static-memory hooks each target needs. Add a single shared file
   `hal/mcu/freertos/static_memory.c` compiled into each STM32G0 target (append
   to the common source list inside `irr_add_stm32g0_firmware`):
   - `vApplicationGetIdleTaskMemory()` returning a static idle TCB + stack.
   - `vApplicationGetTimerTaskMemory()` returning a static timer TCB + stack
     (required because `configUSE_TIMERS 1`).
   - Size the stacks from `configMINIMAL_STACK_SIZE` (128 words) and the timer
     stack `configTIMER_TASK_STACK_DEPTH` (128 words).
4. In each `main.c` (`pc`, `vc`, `wc_psu`), replace `xTaskCreate(...)` with a
   static task using `xTaskCreateStatic` plus a file-scope `StaticTask_t` TCB and
   a `StackType_t` stack of 256 words (matching the current 256-word request).
5. Confirm no `pvPortMalloc`/`vPortFree` call site remains reachable on these
   targets (grep the linked sources). If any shared portable module allocates,
   convert it to caller-owned buffers first (see Task 3).

**Verification**

- `cmake --preset target && cmake --build --preset target` clean; the size gate
  passes.
- Confirm RAM drops by ~4096 B on `pc`/`vc`/`wc_psu` (compare `.size.json`
  before/after). Expected: RAM headroom rises from ~45% to ~90%.
- The self-check `main()` behavior is unchanged (still runs the controller loop).

**Risks / notes**

- The STM32G0 `configUSE_TIMERS 1` timer task must get static memory or the
  scheduler faults at startup. Do not silently drop the timer task.
- Keep the CCU (`hal/mcu/rp2350/freertos/FreeRTOSConfig.h`) untouched: it stays
  dynamic for lwIP/cyw43.

---

## Task 3 — Right-size communication buffers and document the budget

**Current state (verified):**
- Max link frame = `IRR_LINK_FRAME_MAX = 6 (header) + 32 (codec) + 3 (CRC) = 41
  bytes` (`shared/comm/link.h:38`).
- `irr_stream_parser_t.buf` = 41 B, `irr_node_t.txbuf` = 41 B,
  `irr_master_t` parser = 41 B. These are already minimal.
- The RX ring lives in the STM32G0 UART driver (`hal/mcu/stm32g0/uart_driver_stm32g0.c`);
  its size is not yet documented.
- The dominant RAM cost is the FreeRTOS heap (Task 2), not the comm buffers.

**Goal:** measure and document the real worst-case buffer budget, and trim any
over-allocation found (RX ring, task stacks).

**Steps**

1. Read `hal/mcu/stm32g0/uart_driver_stm32g0.c` and record the RX ring capacity
   and any TX staging buffer. Compare against the plan §4.4 illustrative budget
   (VC: 512 B RX ring, 288 B TX, 143 B decoded frame — note the actual decoded
   frame is only 41 B).
2. Compute the worst-case back-to-back burst at 115200 8N1 for the largest
   possible command (PC_START is the largest payload) and size the RX ring to
   hold at least one full frame + one in-flight frame. Document the number in a
   `#define IRR_UART_RX_RING_BYTES` with the derivation in a comment.
3. Reduce the RX ring if it is larger than two frames plus margin.
4. Add a `docs/resource-budgets.md` (or extend `docs/memory-partitions.md`) table:
   per-target RX ring, TX frame buffer, decoded frame buffer, idle/timer stack,
   app stack, and the FreeRTOS heap after Task 2.
5. Do **not** shrink the 41-byte `IRR_LINK_FRAME_MAX` buffers below the frame
   size; that is already minimal.

**Verification**

- `cmake --preset target && cmake --build --preset target` clean; size gate green.
- `cmake --preset sim && ctest --test-dir build/host -L unit --output-on-failure`
  green (no behavioral change; this is measurement + minor constants).

---

## Task 6 — Move non-critical work off the small MCUs (audit + trim)

**Current state (verified):**
- `firmware/CMakeLists.txt` links into `pc`:
  `scheduler.c, moisture.c, standalone.c, maintenance.c, calibration.c,
  local_ui.c` (lines 103–108).
- `vc` links `record.c, config_store.c` plus the shared comm core (lines 137–138).
- History aggregation/query/persist/update are already CCU-only (good).

**Goal:** confirm which of the modules linked into `pc`/`vc`/`wc_psu` are truly
needed there, and remove any that belong on the CCU (history presentation,
configuration authoring, standalone-program UI) without changing behavior that
the controller cores require.

**Steps**

1. For each of the `pc`-linked control modules (`standalone`, `maintenance`,
   `calibration`, `local_ui`, `scheduler`, `moisture`), grep `controllers/pc/main.c`
   for the actual calls. A module that is linked but never referenced (or only
   self-check referenced) is a trim candidate.
2. Remove modules that are only present for `irr_*_selfcheck()` calls and not
   part of the PC's runtime duties. If a self-check is the only user, drop the
   self-check call from `main.c` and remove the source from the `pc` target
   (keep the module in `irr_shared_c` for the CCU/host).
3. Same pass for `vc` (`record.c`, `config_store.c`): keep them only if VC
   identity/calibration persistence is implemented on the VC; otherwise leave as
   the compile-level reservation documented in S11 and record it as a
   hardware-bound deferral rather than trimming blindly.
4. Do **not** remove code that a scenario or unit test exercises against the
   real core; the gate is "what the firmware image actually needs", not "what is
   convenient".

**Verification**

- `cmake --preset target && cmake --build --preset target` clean; record the
  `.size.json` delta for each trimmed target in `docs/resource-budgets.md`.
- `cmake --preset sim && ctest --test-dir build/host --output-on-failure` still
  165/165 (or the current total).

**Risks / notes**

- This is an audit that may conclude "nothing to remove" for `vc`. Record the
  conclusion explicitly rather than forcing a trim.

---

## Task 7 — CCU Phase C: real task set on the RP2350

**Current state (verified):**
- `controllers/wc/ccu/main.c` creates one task (`ccu_main_task`, 2048-word stack)
  that runs discovery + the watering loop over the `irr_master_t`, but:
  - `irr_platform_uart_driver()` is a weak stub returning `NULL` (no Pico SDK
    UART driver), so `bus_up` is false on target.
  - `irr_platform_config_load()` is a weak stub returning `false`.
  - WiFi/lwIP is enabled (`cyw43_arch_enable_sta_mode()`) but no HTTP/SSE task
    exists.
  - No PSU UART task and no storage worker exist.

**Goal:** build the four CCU tasks (bus master, HTTP/SSE server, PSU UART,
storage worker) with the real FreeRTOS task set, sharing the portable
`CcuRuntime`; keep what cannot be hardware-verified a compile-level image with
honest stubs.

**Steps**

1. **Pico SDK UART driver (unblocks the bus):** implement
   `hal/mcu/rp2350/uart_driver_pico.c` providing a strong
   `irr_platform_uart_driver()` using Pico SDK `uart_*` on the RS-485 pins (from
   `requirements/input_documents/`; confirm the CCU USART pins). Implement `set_de`/`tx_busy`/
   `tx_byte`/`rx_available`/`rx_read` with a static RX ring sized per Task 3.
   Replace the weak stub in `ccu/main.c` (remove it, or keep it only as a fallback
   behind `#ifndef`).
2. **Bus-master task:** split `ccu_main_task`'s discovery + watering loop into a
   dedicated bus-master task that ticks `irr_master_t` + `irr_ccu_runtime_tick`
   on a 1 ms beat, exactly as today but on its own task with a measured stack.
3. **HTTP/SSE task:** bind the `irr_http_serve` core over lwIP. The cleanest
   portable path is to reuse the existing `irr_wc_api_routes` and serve them from
   an lwIP `netconn`/raw callback; wire the Pico SDK's
   `pico_cyw43_arch_lwip_sys_freertos` context. Serve `webui/` static assets from
   flash (see the gzip/dist shape from Task 1). On-silicon WiFi credentials are a
   documented hardware gate (Task 22); the task must come up and serve over the
   loopback/STA when credentials exist.
4. **PSU UART task:** add a second UART (PSU link) driver + a task that exchanges
   power state with `PsuController` (reuse `controllers/wc/psu/psu_runtime.h`).
   Until the PSU UART pins/protocol are confirmed, implement a compile-level task
   with an explicit "not wired" status, never a fabricated success.
5. **Storage worker:** add a task that runs the durable `config_store`/`history`/
   `update` operations behind the `irr_ccu_runtime` boot/checkrun calls, using the
   MCU-flash media (and, later, SD per Task 23).
6. **FreeRTOSConfig:** verify `hal/mcu/rp2350/freertos/FreeRTOSConfig.h` has
   `configMAX_PRIORITIES`/`configMINIMAL_STACK_SIZE` sufficient for the 4-task set;
   bump if needed and re-measure.
7. Keep the size gate honest: any path that cannot run on silicon (WiFi creds,
   PSU protocol) stays a weak stub returning a documented error, and the image
   still links.

**Verification**

- `cmake --preset target && cmake --build --preset target` clean; `wc_ccu` links
  within 4 MiB flash / 512 KiB RAM with headroom (size gate).
- `cmake --preset sim && ctest --test-dir build/host --output-on-failure` green
  (host paths unchanged).
- Document what is compile-only vs silicon-verified in `docs/blocked-features.md`.

**Risks / notes**

- This is the largest task and depends on Tasks 2/3 for stack budgeting and Task
  22 for WiFi credentials. Do not claim on-wire success without hardware.

---

## Task 8 — Sim LL-driver fault models (UART overrun, DE timing, ADC latency)

**Current state (verified):**
- `shared/comm/transport.c` already injects corruption/collision/silence.
- The sim drives VC/PC nodes through `irr_bus_t` via `bus_byte_link`; there are no
  driver-level fault models for RX-ring overrun, DE-turnaround, or ADC latency.

**Goal:** add host-only, scoped fault injection for the low-level driver effects
so the scenario runner can exercise them (plan §4.1.1 / rs485 Phase D).

**Steps**

1. In `sim/world/rs485_network.{h,cpp}` add a small `DriverFaults` struct
   (overrun, de_turnaround_ticks, adc_latency_ticks, teardrop) carried per bus
   node, defaulting to disabled.
2. In `Rs485Network::step()`, apply them:
   - **RX overrun:** when enabled and a frame arrives while the node is still
     draining the previous one, drop bytes (the parser already reports
     overflow/error — assert it does).
   - **DE turnaround:** add the configured delay between `set_de(true)` and the
     first `tx_byte`, and between the last byte and `set_de(false)`; make a too-long
     turnaround cause a late response that the master's idle-gap parser rejects.
   - **ADC latency:** delay the sensor value the VC/PC core sees by N beats
     (stale/quality), surfacing the existing VALID/STALE path.
3. Expose each via the simulator API so the testui can toggle them, reusing the
   existing `/faults` or `/topology/*` mutation style
   (`sim/api/sim_api.{h,cpp}`).
4. Add `tests/unit/test_rs485_driver_faults.cpp` (or extend
   `test_rs485_network.cpp`): overrun → one frame error then resync; DE turnaround
   too long → response lost and (optionally) retried; ADC latency → stale sensor.

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean.
- New unit test green; full host suite green.
- `cmake --preset target && cmake --build --preset target` clean — no driver-fault
  symbols in target ELFs (all new code is `irr_sim`/`irr_sim_api`, host-only).

---

## Task 9 — Communication load test (bus-budget check-run)

**Current state (verified):**
- `shared/comm/wire_budget.{h,c}` computes byte/frame/scan/poll/lease/utilisation
  from baud + topology (used by SC06).
- Exchange statistics (`crc_errors`, `retries`, `last_valid_response_age_us`) are
  surfaced in `/network` (S37), but there is no *check* that exercises the bus
  budget as a check-run (gap-plan B2).

**Goal:** add a check-run step that proves the worst-case bus can sustain
polling + active-operation traffic within the lease window at the documented
baud, using the real `irr_wire_budget_compute`.

**Steps**

1. Add a check in the check-run catalog (find the check list in
   `controllers/wc/ccu/check_coordinator.{h,cpp}`) — e.g. `COMM_LOAD` — that:
   - runs `irr_wire_budget_compute` for the current topology (32 VC worst case,
     115200 8N1),
   - asserts `lease_us > poll_cycle_us + active_cycle_us` and
     `utilization_permille <= 1000`,
   - records PASS/FAIL with the computed numbers in the check-run report.
2. Drive it from the C bridge (`check_run_c_api.{h,cpp}`) so `POST /api/v1/check-runs`
   can include it.
3. Add a unit test `tests/unit/test_comm_load_check.c` (or extend
   `test_check_coordinator.cpp`) asserting the check PASSes at 32 VC and FAILs at
   an unrealistic baud (e.g. 2400 baud with 32 VC).

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; new unit test green;
  full suite green.
- Manual: `POST /api/v1/check-runs` includes the new check and its numeric result.

---

## Task 10 — Monthly recurrence (`IRR_RECUR_MONTHLY`)

**Current state (verified):**
- `shared/control/scheduler.h:23–28` has `IRR_RECUR_NONE/DAILY/WEEKLY/N_DAYS`
  only; there is no monthly kind.
- `controllers/wc/api/wc_api.c` already stores a per-zone
  `interval_basis` (week/month) + `interval_days` (1..4) in `irr_wc_zone_t`
  (lines 323–338) and parses them in `handle_config_zones_post` (2994–3004), but
  `sim/api/sim_api.cpp::syncWatering()` ignores per-zone schedules entirely: it
  builds every entry from one global `translate_schedule(cfg)` (which only ever
  yields `IRR_RECUR_DAILY`).

**Goal:** add monthly recurrence to the shared scheduler and bind the per-zone
schedule (from `/config/zones`) to the `WateringLoop` entries.

**Steps**

1. In `shared/control/scheduler.h/.c`:
   - Add `IRR_RECUR_MONTHLY = 4` to `irr_recur_kind_t`.
   - Add a `uint8_t day_of_month` (1..28, to stay valid every month) and reuse
     `hour/minute/window_minutes` for the time-of-day.
   - Add a civil helper `int irr_days_in_month(int year, int month)` and
     `bool irr_recur_matches_day(...)` / `irr_recur_occurrence_epoch(...)` support
     for MONTHLY (first matching day-of-month on/after the epoch's month).
2. Add unit tests in `tests/unit/test_scheduler.c`: monthly occurrence on the
   correct day, month-boundary rollover, a 31st-of-month day clamps (or is
   rejected at init), and a backwards-clock no-reclaim.
3. In `sim/api/sim_api.cpp`:
   - Extend `syncWatering()` to read each zone's schedule (kind/period/start_time/
     weekday_mask/interval_days/interval_basis) and set a per-entry
     `irr_recurrence_t` instead of the single shared schedule. Map:
     - `interval_basis == month` → `IRR_RECUR_MONTHLY`, `day_of_month` from the
       schedule start (or `interval_days`).
     - `interval_basis == week` + `interval_days` → `IRR_RECUR_N_DAYS` or
       `IRR_RECUR_WEEKLY` with `weekday_mask`.
   - Include the zone schedule in the watering fingerprint so a zone change
     rebuilds the loop.
4. Keep the global `translate_schedule(cfg)` as the fallback for entries whose
   zone has no explicit schedule.
5. Add an integration test (extend `tests/integration/test_dose_cycle.c` or
   `test_moisture_dose.c`) that configures a monthly zone schedule and asserts the
   corresponding entry is created with `IRR_RECUR_MONTHLY`.

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; `test_scheduler` +
  new tests green; full suite green.
- `cmake --preset target && cmake --build --preset target` clean (`scheduler.c`
  is linked into `pc` and `wc_ccu`).

---

## Task 11 — Implement `/config/zones/retype` (network-type mutation)

**Current state (verified):**
- `handle_config_zones_retype` (`wc_api.c:3148`) forwards to
  `handle_config_zones_edit(..., IRR_WC_ZONE_RETYPE)`, which calls
  `g_world_src.zone_cmd`.
- `irr_sim_api_world_zone_cmd` (`sim_api.cpp:1785`) returns `true` as a **no-op**
  with the comment "no network-type field in the physical model".
- `sim/world/topology.h` `LineState` has no network-type field.

**Goal:** give the sim line model a network type and make retype actually change
it (and resync), so the product UI's Configuration → Zones editing is real.

**Steps**

1. Confirm the network-type vocabulary from `requirements/input_documents/system.md` §4 and
   the fixture `configs/*.yaml` (`pyramid`, `trunk`, and the single-feed `line`).
   Document the chosen enum in a code comment.
2. Add `enum NetworkType { kLine, kTrunk, kPyramid }` (or the confirmed set) and
   a `NetworkType network_type = kPyramid;` field to `LineState`
   (`sim/world/topology.h`).
3. Serialize/deserialize it in `sim/world/topology_io.{h,cpp}` (strict JSON), and
   default it in `makeDefaultTopology()`.
4. In `irr_sim_api_world_zone_cmd`, implement `IRR_WC_ZONE_RETYPE`: read
   `cmd->kind` (the new type), find the line by `cmd->pc_id`/`cmd->line_id`,
   change `network_type`, re-run `SimEnvironment::propagate` + `g_network.resync`,
   and return false for an unknown id/type (→ 404).
5. Expose `network_type` in the WC zones projection (`wc_api.c` zone_write +
   the `read_topology` snapshot) so the UI can show/edit it.
6. Update the `/config/zones/retype` handler contract in `docs/API.md`.

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; extend
  `tests/unit/test_simui_topology.cpp` (serialization + default) and
  `tests/integration/test_wc_sim_bridge.c` (retype → GET reflects the new type,
  unknown id → 404).
- `cmake --preset target && cmake --build --preset target` clean — no
  topology/retype symbols in target ELFs.

---

## Task 12 — Persist per-zone irrigation config (g_zones) via config_store

**Current state (verified):**
- `controllers/wc/api/wc_api.c`:
  - `g_zones[IRR_WC_MAX_ZONES]` (36 entries, `irr_wc_zone_t`) is in-memory only;
    reset to zero in `irr_wc_api_init` (line 644).
  - `g_settings` + `g_settings_store` are already persisted in a second two-slot
    store appended after the history ring (`IRR_WC_API_SETTINGS_OFF`, lines
    30–36, 640–642) and saved/loaded by `irr_wc_api_persist_load/save`.
  - The backing layout is fixed: `2*config slots + update stage + 64*history +
    2*settings slots`.

**Goal:** persist `g_zones` (per-zone irrigation + schedule) so zone edits
survive process restart, matching the S37 note that this was deferred.

**Steps**

1. Extend the backing layout in `wc_api.h` (the `IRR_WC_API_*` macros): add a new
   zone region after the settings region, sized to hold a serialized copy of
   `IRR_WC_MAX_ZONES` zone records. Serialize each `irr_wc_zone_t` into a
   fixed-size binary record (the struct is small and bounded; add an explicit
   packed form to avoid padding/endianness drift).
2. Add `zones_persist()` / `zones_load()` helpers next to `settings_persist()` /
   `settings_load()`:
   - Persist into a third two-slot `irr_config_store_t` (or a single append region
     if a two-slot commit is unnecessary — prefer two-slot for torn-write safety,
     consistent with the existing store).
   - Load on `irr_wc_api_init` after `settings_load()`, and in
     `irr_wc_api_persist_load` after `settings_load()`.
3. Call `zones_persist()` after every successful `/config/zones` mutation
   (`handle_config_zones_post` and the forwarded `zone_cmd` handlers). Gate the
   commit so a failed write leaves the prior valid zone set (the config_store CRC
   is the atomic point).
4. Reconcile with `zones_seed()`: only seed from the legacy global config when
   there is no persisted zone region, so a restart does not overwrite saved zones
   with migrated defaults.
5. Add `tests/unit/test_wc_persist.c` coverage: save zones → load → identical;
   torn-write leaves the previous valid set; missing region falls back to seed.

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; `test_wc_persist`
  green; full suite green.
- Manual: `sim_wc_server --persist <path>` — POST a zone change, restart, GET
  `/config/zones` shows the change.

---

## Task 22 — WiFi provisioning + local UI (OLED/LCD, buzzer, buttons, QR/URL)

**Current state (verified):**
- `shared/control/local_ui.{h,c}` implements fault-vs-ack distinction and LED
  priority only.
- No display/buzzer/button/QR code exists; WiFi credentials are a documented
  hardware gate (`docs/blocked-features.md`, S17/S37).
- `wc_api.c` has `g_settings` (diagnostic mode) persisted; no WiFi provisioning
  fields.

**Goal:** add the local user interface + WiFi provisioning *flow* as portable,
host-testable logic, and leave only the physical driver bring-up as a hardware
gate.

**Steps**

1. Extend `shared/control/local_ui.{h,c}` (or add `shared/control/provisioning.{h,c}`)
   with a small `irr_provisioning_t` state machine:
   - states: NO_WIFI / CONNECTING / CONNECTED / AP_MODE / CREDENTIALS_SET.
   - a bounded credential record (SSID ≤ 32, passphrase ≤ 64) stored via
     `config_store` (reuse Task 12's zone region or a new settings field).
   - a "display current URL/QR when network available" output string the UI can
     render, and a "show disconnected vs system-fault" status distinction.
2. Add `GET/POST /api/v1/config/network` (SSID/passphrase/status) to `wc_api.c`
   following the `config/settings` pattern; persist credentials through the
   durable backing.
3. Wire the LED pattern table from `wc.md` (provisioning > running > ready >
   fault > off) into `local_ui`, using the existing priority order.
4. Render a QR (a small client-side QR or a static placeholder URL) in
   `webui/js/sections/configuration.js` + `webui/js/sections/dashboard.js` for the
   current URL.
5. Add host unit tests `tests/unit/test_provisioning.c`: credential round-trip,
   invalid-SSID rejection, AP-mode vs connected status transitions.
6. Record the physical drivers (OLED/LCD controller, buzzer GPIO, button GPIO)
   as explicit hardware gates in `docs/blocked-features.md`; do not fabricate
   driver success.

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; new unit test green;
  full suite green.
- `cmake --preset target && cmake --build --preset target` clean (the portable
  provisioning core links into `wc_ccu`; the display/buzzer drivers remain weak
  stubs).

---

## Task 23 — SD-backed long-term history + streaming export

**Current state (verified):**
- `shared/data/media.h` already has `IRR_MEDIA_SD` (block-aligned overwrite).
- `shared/data/history.h` is a bounded ring (24-byte entries) over an
  `irr_media_t`; the WC host uses a 64-slot FRAM-backed ring
  (`IRR_WC_API_HISTORY_SLOTS 64`).
- `/history/export` (`wc_api.c:2564`) serializes only the ≤64-slot in-memory ring
  into a bounded buffer; no streaming, no SD.

**Goal:** retain 100+ days of history on an SD-style medium and stream export
without unbounded RAM.

**Steps**

1. Add `hal/host/sd_file_media.{h,c}` (host substitute, mirroring `file_media`)
   that exposes a large `IRR_MEDIA_SD` region backed by a file, so the 100-day
   retention test is runnable off-silicon.
2. Add a large-ring history configuration: a second `irr_history_t` over the SD
   medium sized for 100 days at the worst-case sample rate (compute the entry
   count from the plan §7.5 sample cadence). Keep the FRAM ring as the short-term
   hot store; the SD ring is the long-term store.
3. Add an append path that spills from the hot ring to the SD ring (bounded,
   gap-visible on SD removal, reusing `irr_history_*` recovery).
4. Rewrite `handle_history_export` to stream: iterate `irr_query_range` in
   bounded pages and write each page with `irr_http_send_chunk` (extend
   `shared/net/http.h/.c` if chunked body send is not already exposed for
   non-SSE responses). Keep CSV/JSON formats; keep `Content-Type` correct.
5. Add `tests/unit/test_sd_history.c` (wrap/eviction over a large ring,
   torn-write, SD-removal gaps) and extend `tests/integration/test_wc_api.c`
   (streaming export paginates and terminates).

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; new tests green; full
  suite green.
- `cmake --preset target && cmake --build --preset target` clean (`history.c`/
  `query.c` already link into `wc_ccu`; the host SD substitute stays host-only).

---

## Task 25 — Tank fullness from the PC LEVEL sensor (not the WC stub)

**Current state (verified):**
- `irr_wc_world_t.capacity_ml/water_ml` are projected from
  `SimTopology.wc.tank_*_ml` (`sim/world/wc_projection.cpp`, `topology.h`).
- The PC has no LEVEL sensor in `PcState`; VC moisture already travels over the
  wire via `IRR_MSG_TELEMETRY` (S35), but there is no PC LEVEL telemetry.

**Goal:** source tank capacity/water from the PC's LEVEL sensor over RS-485, per
`pc.md:15`, with the WC stub as the fallback.

**Steps**

1. Add a `level_ml` (or `level_mm` + geometry) + `level_valid` field to
   `PcState` in `sim/world/topology.h` and seed/serialize it
   (`topology_io.{h,cpp}`).
2. Extend the PC node to answer a telemetry read with the level (extend
   `controllers/pc/pc_node.{h,c}` `apply` to serve `IRR_MSG_TELEMETRY` with a
   level value, mirroring `vc_node`'s moisture telemetry), and add a
   `readTelemetry`-style method on `Rs485Network` for PC LEVEL
   (`sim/world/rs485_network.{h,cpp}`).
3. In `sim/api/sim_api.cpp`, populate the projected `capacity_ml`/`water_ml`
   from the PC level reading when valid, and fall back to `topo.wc.tank_*_ml`
   when the PC level is stale/missing (honoring the "no fabricated data"
   invariant).
4. Update `sim/world/wc_projection.{h,cpp}` accordingly, and surface `level_valid`
   in `/telemetry/current`.
5. Add tests: `test_rs485_network.cpp` (PC level telemetry round-trip over the
   wire) and `test_wc_sim_bridge.c` (valid level → capacity/water reflect it;
   stale level → fallback/unknown).

**Verification**

- `cmake --preset sim && cmake --build --preset sim` clean; new tests green; full
  suite green.
- `cmake --preset target && cmake --build --preset target` clean (`pc_node.c` is
  linked into `pc`; the projection stays host-only).

---

## Task 27 — Create `plans/1793046562332-webui-update-plan.md` + doc reconcile

**Current state (verified):**
- `docs/implementing.md` S37 references `plans/1793046562332-webui-update-plan.md`,
  which does not exist.
- The content lives inline in `plans/irrigation-system-plan.md` lines 1536–2022
  (the "# WebUI Update Plan" section).
- `docs/GUIDE.md` line 22 still says `docs/implementing.md` covers "S01–S30" (it now
  goes to S38).

**Steps**

1. Create `plans/1793046562332-webui-update-plan.md` by copying the inline
   section (lines 1536–2022 of `irrigation-system-plan.md`) verbatim.
2. In `irrigation-system-plan.md`, replace the inlined section with a short
   pointer: `See plans/1793046562332-webui-update-plan.md.`
3. Update `docs/GUIDE.md`:
   - the `docs/implementing.md` row (S01–S30 → S01–S38),
   - add a row for `plans/1793046562332-webui-update-plan.md`,
   - add a row for `plans/remaining-implementation-plan.md` (this file).
4. Update the `docs/implementing.md` S37 reference if the path differs after the move.

**Verification**

- `grep -rn "1793046562332-webui-update-plan" docs/implementing.md plans/` resolves to
  an existing file.
- No other dangling references to `S01–S30`.

---

## Documentation and plans update matrix

Every task must land its doc/plan updates in the same increment as the code (the
project rule: "documentation is maintained throughout, not postponed to the end").
This matrix lists, per task, every doc or plan file to touch. Files not listed for
a task must still be checked for drift (e.g. stale file/function names).

Legend: **R** = add new routes/schema, **S** = status/outcome update, **N** = new
module/file entry, **A** = append record, **X** = no change expected.

| Doc/plan file | T1 | T2 | T3 | T6 | T7 | T8 | T9 | T10 | T11 | T12 | T22 | T23 | T25 | T27 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `docs/implementing.md` (append S39+) | A | A | A | A | A | A | A | A | A | A | A | A | A | A |
| `README.md` (build/run/sections/routes) | S | · | · | · | S | · | · | S | S | S | S | S | · | · |
| `docs/FILE-INDEX.md` (files/functions) | N | N | N | S | N | N | N | N | N | N | N | N | N | N |
| `plans/irrigation-system-plan.md` | S | · | · | · | S | S | · | S | S | S | S | S | S | S |
| `docs/API.md` (routes/JSON) | · | · | · | · | S | S | S | S | R | R | R | R | S | · |
| `docs/ARCHITECTURE.md` (layers/modules) | · | S | · | S | S | S | · | S | S | S | S | S | S | · |
| `docs/MODULES.md` (per-module APIs) | · | S | S | S | S | · | · | S | S | S | S | S | S | · |
| `docs/STORAGE.md` (media formats) | · | · | · | · | S | · | · | · | · | S | S | S | · | · |
| `docs/BUILD.md` (targets/options) | S | S | · | S | S | · | · | · | · | · | S | · | · | · |
| `docs/TESTING.md` (test↔behavior map) | S | · | · | · | · | S | S | S | S | S | S | S | · | · |
| `docs/GUIDE.md` (ToC rows) | S | · | · | · | · | · | · | · | · | · | · | · | · | S |
| `plans/webui-build-and-memory-plan.md` (stale status) | S | · | · | · | · | · | · | · | · | · | · | · | · | · |
| `plans/rs485-runtime-plan.md` (Phase C/D status) | · | · | · | · | S | S | · | · | · | · | · | · | · | · |
| `plans/integrate-unwired-modules.md` (status) | · | · | · | · | S | · | · | · | · | · | · | · | S | · |
| `plans/host-ccu-harness-plan.md` (status) | · | · | · | · | S | · | · | · | · | · | · | · | · | · |
| `docs/blocked-features.md` (resolved/deferred) | S | S | S | S | S | S | S | S | S | S | S | S | S | S |
| `README.md` (commands/options) | S | · | · | · | S | · | · | · | · | · | S | · | · | · |
| `docs/memory-partitions.md` (size tables) | · | S | S | S | S | · | · | · | · | · | · | · | · | · |
| `docs/capability-matrix.md` (pin/peripheral) | · | · | · | · | S | · | · | · | · | · | S | · | S | · |
| `docs/standalone-diagnostic-cli.md` | · | · | · | · | · | · | · | · | · | · | · | · | · | · |

Concrete doc tasks folded into specific work items:

- **Task 1** — flip `plans/webui-build-and-memory-plan.md` status from "plan only"
  to "implemented"; add the `IRR_WEBUI_MINIFY` note to `README.md`.
- **Task 2/3/6** — refresh `docs/memory-partitions.md` size tables after each
  build; document the buffer budget + static-allocation decision in
  `docs/BUILD.md` and `docs/ARCHITECTURE.md`.
- **Task 7** — update `plans/rs485-runtime-plan.md` (Phase C done), `docs/blocked-features.md`
  (what is compile-only vs silicon-verified), and `docs/capability-matrix.md`
  (CCU UART pins once confirmed).
- **Task 10/11/12/25** — update `docs/API.md` routes/schema, `docs/MODULES.md`
  (`scheduler` monthly kind, zone model, LEVEL telemetry), `docs/STORAGE.md`
  (zone persistence format), `docs/TESTING.md` (new test→behavior rows).
- **Task 22** — add the provisioning/network route to `docs/API.md`, the local-UI
  module to `docs/MODULES.md`, and the OLED/button/buzzer hardware gate to
  `docs/blocked-features.md`.
- **Task 23** — document the SD history + streaming export format in
  `docs/STORAGE.md` and `docs/API.md`.
- **Task 27** — `docs/GUIDE.md` ToC (S01–S38 + the two new plan files), plus
  the `irrigation-system-plan.md` inline-section extraction.

Standing rule (already in the plan's Global verification): append a new `Snn`
entry to `docs/implementing.md` with goal/results/gate for each landed task, and
reconcile every item it resolves or defers in `docs/blocked-features.md`.

---

## Global verification (run after each integrated batch)

```sh
cmake --preset sim && cmake --build --preset sim
ctest --test-dir build/host --output-on-failure --no-tests=error
cmake --preset target && cmake --build --preset target   # size gate
```

Run the doc/plan updates above in the same increment; do not batch them to the
end. `docs/blocked-features.md` and `docs/implementing.md` are updated with every
task, per the project's execution rules.
