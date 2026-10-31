# Integrate unwired modules (S34)

Follow-up to the "implemented but not integrated" audit. Each listed module is
either **wired now** (testable on the host) or **deferred with a concrete
blocker** (hardware or protocol work that cannot be validated here).

## Decisions

### Implement now (host-testable)

**Phase 1 — Wire the host clock seam.**
`hal/include/hal.h` + `hal/host/hal_host.{h,c}` (`irr_hal_now_us`,
`irr_hal_tick_interval_us`) are currently dead: the sim reads `g_sim.now_us`
directly and the target uses `xTaskGetTickCount`. Make the sim drive the seam so
the two clocks are one source of truth on the host.

- `sim/api/sim_api.cpp`: in `irr_sim_api_init()` call
  `irr_hal_host_set_tick_interval(g_sim.step_dt_us)`; in `irr_sim_api_tick()`
  call `irr_hal_host_set_now(g_sim.now_us)` after advancing time.
- `sim/CMakeLists.txt`: link `irr_hal_host_io` into `irr_sim_api`.
- Test `tests/unit/test_hal_clock.c`: after each tick,
  `irr_hal_now_us() == irr_sim_api_now_us()` and `irr_hal_tick_interval_us() == 10000`.

**Phase 2 — Enable the moisture campaign through the sim.**
`shared/control/moisture.c` + the `WateringLoop` moisture path are implemented
and unit-tested (`test_watering_loop.cpp`), but `syncWatering` hardcodes
`moisture_enabled = false` (sim_api.cpp:177), and `stepWatering` feeds moisture
in the wrong units (percent vs the campaign's permille). Plumb a real config
switch through and correct the units.

- `controllers/wc/api/wc_api.h`: add `bool moisture_enabled` and
  `int32_t humidity_target_pct` to `irr_wc_watering_cfg_t`.
- `controllers/wc/api/wc_api.c`: model gains `moisture_enabled` (default false);
  `irr_wc_api_get_watering_cfg` copies it + `humidity_target_pct`; the
  `/api/v1/config/watering` GET/POST handle `"moisture_enabled"`.
- `sim/api/sim_api.cpp`:
  - `syncWatering`: include the new fields in the fingerprint; when enabled,
    set `e.moisture_enabled = true` and fill `e.moisture` from
    `humidity_target_pct`/`portion_ml` (dry = target-10, wet = target, dose =
    portion_ml*1000 ul, soak 30 min, daily cap 4x dose).
  - `stepWatering`: convert the VC `moisture_pct` (percent) to permille
    (`value = pct * 10`) before passing to the loop.
- Test `tests/integration/test_moisture_dose.c`: config with
  `moisture_enabled=true` + `humidity_target_pct=60`; the default VC
  (moisture 30%) reads dry (300 < 500 permille), so a moisture dose is released
  and `doses_released >= 1`.

### Deferred (concrete blocker, documented not faked)

- **Telemetry wire path** (`IRR_MSG_PING`/`IRR_MSG_TELEMETRY`): `node_runtime`
  is request/response only; there is no telemetry push/poll protocol. In-memory
  telemetry stays until a TELEMETRY request/response is specified.
- **`irr_link_t` supervisor** (link.c retry/dedupe/lease): only meaningful on a
  lossy target link; the sim bus is collision/corruption-injectable but clean in
  the watering path. Wire during target bring-up.
- **On-wire discovery/address-assignment** (`discovery.c`): the message catalog
  has no SET_ADDRESS, so target discovery is blocked; the provisional static
  inventory in `wc/ccu/main.c` remains.
- **PSU loop + PSU↔CCU UART**: needs the RP2350 Pico SDK UART driver and a power
  sequencing spec.
- **Check-run / storage on target**: needs config-from-flash + HTTP bind (lwIP
  bring-up).
- **Vestigial code** (`host_adapter.{h,c}`, `codec_json.{h,c}`,
  `wire_budget.{h,c}`): candidates for removal; left in place pending a
  keep/remove decision (they are unit-tested but unused in production).

## Verification

- `cmake --build build/host` clean.
- `ctest --test-dir build/host -E 'scenario_'` all pass (62 + new tests).
- `cmake --build build/host --target firmware` size gate clean.


## S39 status

Provisioning/local-UI flow, monthly recurrence, per-zone persistence, retype,
PC LEVEL telemetry, SD history/streaming export and the comm-load check are now
implemented. Remaining hardware-bound items are recorded in
`docs/blocked-features.md`.
