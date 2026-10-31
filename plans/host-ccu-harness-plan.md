# Host CCU Harness — Hardware→Host Substitutes (Plan)

Run the full WC/CCU application on the host with portable HAL substitutes for
every piece of hardware, and add a time-scale control (x1/x2/x10) for fast
testing. The goal is that the *same* CCU application code (coordinators,
watering loop, bus master, HTTP API, storage) runs against host implementations
of the peripherals, so the whole watering + diagnostics + persistence cycle is
testable and speed-runnable on a dev machine before any silicon.

## Status (implemented S32 + S33)

- Phase 1 (HAL seam) — DONE: `hal/include/hal.h` (+ host impl `hal/host/hal_host.{h,c}`).
- Phase 2 (file storage) — DONE: `hal/host/file_media.{h,c}` + `irr_wc_api_persist_load/save`
  wired into the WC config/history/update backing (`--persist` in `sim_wc_server`).
- Phase 3 (host timer + sim clock) — DONE: `irr_hal_now_us`/`irr_hal_tick_interval_us`.
- Phase 4 (host CCU harness) — DONE: `sim_wc_server` runs the full dose cycle
  (VC open → PC start → deliver → PC stop → VC close) over the virtual bus;
  `Rs485Network` now runs real `irr_pc_t` cores and `stepWatering` dispatches
  every command kind with full feedback + moisture.
- Phase 5 (speed presets + determinism) — DONE: `--speed` flag + `test_sim_speed`
  + `test_dose_cycle` end-to-end dose determinism.

## Hardware → host substitute map

| Target hardware | Host substitute | Status |
| --- | --- | --- |
| STM32 LL USART / RS-485 transceiver | `irr_byte_link_t` over the virtual `irr_bus_t` (`bus_byte_link`) | done (S31) |
| RS-485 network (PC+VC discovery) | `Rs485Network` (real `irr_vc_t` cores over `irr_bus_t`) | done (S30/S31) |
| WiFi + lwIP | real POSIX HTTP/SSE server (`wc_api` + `irr_host_net` socket) | done (S17) |
| MCU flash (NOR/FRAM/SD) | file-backed `irr_media_t` (save/load to disk) | **new** |
| MCU SysTick timer | host timer (POSIX/FreeRTOS host tick) | **new (formalize)** |
| MCU RTC / calendar | sim time (`irr_time_us` = `g_sim.now_us`) | done (formalize) |
| Pressure/flow/valve/soil sensors | hydraulic sim + `VcState`/`PcState` | done |
| RS-485 DE / UART driver | `uart_byte_link` + mock driver (host test) | done |

## What already exists (reuse, don't rebuild)

- **Time scale already exists**: `g_sim.speed` (default 1.0) — set via
  `POST /api/v1/sim/control {"action":"speed","speed":<n*1000>}` (2000=x2,
  10000=x10). `irr_sim_api_tick()` advances `now_us += step_dt_us * speed`.
- Host HTTP server (8080/8081), WC API, sim API, static UI.
- `WateringLoop` + coordinators already run on host (in `sim_api.cpp`).
- `CcuRuntime` (S31) — the portable CCU main cycle.
- Host FreeRTOS POSIX port (`hal/host/freertos`, used by `rtos_*` tests).

## New work (phases)

### Phase 1 — Portable HAL seam (`hal/include/hal.h`)
One header (or a small set) exposing the seams the CCU app uses, with host and
target implementations:
- clock/timer: `irr_hal_now_us()`, `irr_hal_tick_interval_us()`
- storage: `irr_hal_media_load()`, `irr_hal_media_save()` (wrap `irr_media_t`)
- network: `irr_hal_http_serve_*` (already effectively `wc_api`/`irr_host_net`)
- bus: `irr_byte_link_t` (already)
This makes the CCU app literally the same source on host and target; target
implementations are the existing stubs (no fabricated success).

### Phase 2 — File-backed storage (`hal/host/file_media.{h,c}`)
An `irr_media_t` (MCU-flash kind) whose `backing` buffer is loaded from and
saved to a file. Wire `persist` / `history` / `config_store` / `update` to it on
host so CCU state survives process restart.
- Test: write → save → reload → identical bytes; torn-write recovery via
  `irr_fault_injector_t` at the file boundary.

### Phase 3 — Host timer + sim-time clock
- `irr_hal_now_us()` on host returns sim time (`g_sim.now_us`); on target
  returns the MCU tick.
- Host timer (FreeRTOS POSIX tick, or a POSIX interval timer) drives the CCU
  app beat at 1 ms wall-clock; the sim advances virtual time by `speed` per beat.

### Phase 4 — Host CCU harness (`apps/wc_ccu_host` or extend `sim_wc_server`)
A host binary running the **full** CCU task set on the host clock:
1. bus master — discovery + poll over `Rs485Network` (feeds `Feedback`),
2. `CcuRuntime` watering cycle (`irr_ccu_runtime_tick`),
3. HTTP/SSE server (`wc_api`),
4. file storage worker,
5. PSU comm — a stub/mock.
This replaces the partial host wiring in `sim_api.cpp` (which today only drives
VC open/close + the watering loop), making the harness the single CCU entry
point shared with the target `ccu_main_task`.

### Phase 5 — Time-scale presets + determinism test
- Expose x1/x2/x10 (and pause/step) as named presets: CLI flag
  (`--speed 1|2|10`) + a UI control in the simulator panel.
- Add a test that runs the same watering scenario at x1, x2 and x10 and asserts
  identical final state (determinism under scaling) and that wall-clock time to
  finish drops proportionally.

## Verification

- Unit: `file_media` save/load + torn-write; clock mapping; bus-master poll.
- Integration: full harness — discovery → schedule → open → dose → close →
  persist → restart → state recovered; schedule/manual/moisture paths.
- Time-scale: x1/x2/x10 → identical final state.
- Gates: host `ctest` green; target firmware size gate unchanged (host-only
  code never linked into the four MCU images).

## Out of scope (still real-hardware)

- Real WiFi/cyw43 bring-up, real PSU UART, real MCU flash and pin-level driver
  verification remain hardware bring-up; on target these stay the existing
  stubs/sim.


## S39 status

The host harness still covers the portable runtime; the CCU task set now exists
as a compile/size-gated image with a real Pico UART driver and honest stubs for
HTTP/PSU/storage.
