# Module Reference

Per-module reference for the portable core, controllers and simulator. For the
quick file/function lookup use `docs/FILE-INDEX.md`; for the persistence formats use
`docs/STORAGE.md`.

---

## `shared/control/`

### `time` — two-clock contract (SYS-T-016)

- `irr_time_us` (int64 µs), `IRR_TIME_NEVER` sentinel.
- `irr_calendar_t` (UTC wall-clock + `valid` + `utc_offset_min`).
- `irr_time_add_us` (saturating), `irr_time_between` (non-negative),
  `irr_time_compare`, `irr_time_is_due`.

### `units` — checked scaled arithmetic (SYS-T-015)

- `irr_scaled_t { value, scale }` (physical = value × 10^scale).
- `irr_mul_i64`/`irr_div_i64` (checked), `irr_scaled_mul`/`irr_scaled_div`,
  `irr_sat_add_i64`/`irr_sat_sub_i64`, `irr_in_range_i64`, `irr_clamp_i64`.
- All overflow is rejected or clamped; a wrapped dose/pressure cannot occur.

### `event` — event contract (SYS-T-013)

- `irr_event_t { time, priority, device_id, seq, type, data }`.
- `irr_event_compare` — deterministic total order (lower priority first, then
  seq). Priorities: POWER < PHYSICAL < DELIVERY < CONTROL < ASSERT.

### `command` — bounded command queue (SYS-T-013)

- `irr_command_t`, `irr_command_queue_t`; push/pop/count/full. Fixed capacity.

### `quality` — measurement quality

- `irr_quality_t` enum (header only); used by telemetry to mark stale/short/open.

### `scheduler` — recurrence + civil↔epoch (SYS-T-005)

- `irr_recurrence_t { kind (DAILY/WEEKLY/N_DAYS), weekday_mask, n_days, anchor_epoch,
  hour, minute, window_minutes }`.
- `irr_calendar_to_epoch` / `irr_epoch_to_calendar` (Hinnant civil algorithms),
  `irr_epoch_weekday` (0=Monday).
- `irr_scheduler_t` with `advance` (counts missed), `due`, `claim`.
  Kinds: daily, weekly, every-N-days and `IRR_RECUR_MONTHLY` (`day_of_month`
  1..31; values beyond a month's length clamp to its last day).
  (at-most-once), `restore`.

### `moisture` — moisture campaign (WC-T-002)

- `irr_moisture_t` bounded dose + post-soak + rolling daily cap.
- `init`, `restore`, `update`, `record_dose`, `reach_target`.

### `standalone` — standalone PC authority (PC-F-002)

- `irr_standalone_t`; `load`/`readback` (sets valid)/`enable` (explicit)/
  `set_mode` (rejects during delivery; AUTO needs valid+enabled).
- `irr_standalone_program_valid` checks count, selected recurrence semantics and
  positive non-sentinel doses, independently of caller authority flags. Empty
  programs can be loaded disabled but cannot become verified/enabled AUTO work.
- Loading during delivery is refused; accepted replacement clears valid/enabled.
  Readback validates both copies before comparison and any failure revokes both
  authority flags, without inventing an actuator stop. Successful verification
  does not grant enable. Undefined modes are rejected. These are portable contract
  guards, not complete PC-only scheduling, persistent boot authority or hardware
  calibration/diagnostic integration.

### `maintenance` — fill/blow-out/refill/counters/power-off (WC-F-006)

- `irr_maintenance_t`, `irr_service_counters_t`.
- `irr_maint_begin/apply/end` (bounded, fill = commissioning only, blow-out = no
  accounting), `irr_tank_refill` (reconciles + clears empty-tank via preflight),
  `irr_maint_reset_counters` (lifetime retained), `irr_maint_ready_poweroff`,
  `irr_maint_record_consumption`.

### `calibration` — setpoint edits (SYS-T-008)

- `irr_calibration_t`, `irr_cal_field_t { DRY, WET, MAX_PRESSURE, DOSE }`.
- `irr_calibration_set` validates range/order, increments `revision` on commit.

### `provisioning` — bounded WiFi credential state machine

- `irr_provisioning_t`: NO_WIFI / CONNECTING / CONNECTED / AP_MODE /
  CREDENTIALS_SET; validates SSID (1..32) and passphrase (empty or 8..64).
- `irr_provisioning_status_str` distinguishes `disconnected` from
  `system_fault`; `irr_provisioning_display_url` returns the URL/QR text only
  when connected. Radio/OLED/buzzer/button drivers stay hardware gates.

### `local_ui` — fault/ack + LED (SYS-T-007)

- `irr_local_ui_t`, `irr_led_pattern_t`.
- `report_fault`/`acknowledge`/`inhibited`/`led`; ack never clears the condition
  (SC69); LED priority fault > provisioning > running > ready > off.

---

## `shared/comm/`

### `crc24` / `hash` (COM-T-005)

- `irr_crc24` (CRC-24/OpenPGP, check value `0x21CF02`).
- `irr_crc32` / `irr_hash_*` (CRC-32 IEEE, check value `0xCBF43926`).

### `codec` / `codec_json` / `message` (COM-T-006)

- `irr_msg_t` catalog (PING, TELEMETRY, discovery HELLO/HELLO_ACK, OPEN/CLOSE,
  STATUS/STATUS_ACK) with per-type byte budgets.
- `irr_dev_role_t` (VC/PC) carried in `HELLO_ACK` so discovery distinguishes a PC
  from a VC.
- `irr_msg_pack`/`irr_msg_unpack` (strict, rejects trailing/short/CRC).
- `irr_msg_json_encode`/`decode` for golden vectors and host tooling.

### `json` — bounded JSON writer + strict parser (COM-T-012)

- Writer: `irr_json_w_*` into a caller-owned buffer (flags overflow).
- Parser (reader): `irr_json_begin_object/array`, `irr_json_next_key`,
  `irr_json_array_next`, `irr_json_read_string/int/bool/null`, `irr_json_skip_value`,
  `irr_json_end_object`. Rejects malformed/trailing/non-finite; no allocation.

### `link` — framed link, sessions, dedup, leases (COM-T-005)

- `irr_link_frame_t` (address + session + seq + CRC), `irr_link_frame_pack/unpack`.
- `irr_link_t` with retry/timeout, `new_session`, `request`, `tick`, `accept`.
- `irr_lease_t` with `renew` (absolute extension, expiry wins at exact boundary).

### `transport` / `discovery` (COM-T-007)

- `irr_bus_t` virtual bus with `add_node`, `send`, `step`, `inject_corruption`.
- `irr_discovery_assign` resolves collisions and assigns addresses.

### `bus_service` / `node_identity` / `pc_status_poll` / `wire_budget` (COM-T-009, COM-T-010, COM-T-011)

- `irr_bus_service_*` — master-side one-outstanding-transaction service with
  class priority, bounded waits/pre-send retries, response turnaround, and exact
  destination/source/session/sequence/type correlation. SAFETY requests preempt
  lower-class work; a full queue is reported, never silently dropped.
- `irr_node_identity_*` — per-node serial/role/address record in a reserved
  flash region; a blank/corrupt record leaves compile-time defaults in effect.
- `irr_pc_status_poll_*` — bounded PC_STATUS polling (one outstanding poll per
  operation, correlated by session/sequence; exponential backoff).
- `irr_wire_budget_compute` for bounded frame budgets.

---

## `shared/data/` (persistence) — see also `docs/STORAGE.md`

| Module | Role | Public API |
| --- | --- | --- |
| `media` (FLS-T-001) | 4 media kinds + fault injection | `irr_media_init/read/write/erase`, `irr_fault_reset` |
| `record` (FLS-T-002) | explicit record encoding | `irr_record_encode/decode/encoded_size` |
| `config_store` (FLS-T-002) | two-slot torn-safe commit | `irr_config_store_init/recover/commit/load` |
| `revision` (FLS-T-002) | staged revision + unarm fallback | `irr_revision_*` |
| `append_log` (FLS-T-002) | linear append log | `irr_append_log_init/recover/append/read` |
| `storage` | fixed-record in-memory probe | `irr_storage_*` |
| `history` (FLS-T-008) | ring store (wrap/gaps/eviction); channels telemetry/event/checkrun/watering; hot FRAM ring + long-term SD ring (144k samples ≈ 100 days at 1/min) | `irr_history_*` |
| `query` (FLS-T-008) | range/cursor + aggregation | `irr_query_range`, `irr_query_aggregate` |
| `persist` (FLS-T-008) | identity/water/counter snapshot | `irr_persist_*` |
| `update` (SYS-T-012) | chunked staged transfer | `irr_update_*` |

---

## `shared/net/`

### `http` — minimal HTTP/1.1 server core (COM-T-012)

- `irr_http_stream_t` (read/write callbacks — transport-agnostic).
- `irr_http_route_t` fixed method/path table; `irr_http_serve` parses one request
  (strict line/header/body limits), dispatches, responds.
- `irr_http_respond` (Content-Length), `irr_http_respond_json`,
  `irr_http_sse_begin/send/end` (chunked `text/event-stream`).

---

## `controllers/`

### PC — `pc/pc_controller.{h,c}` (C11) (PC-T-004, PC-T-005)

Arbiter over 4 outlets with a protection lattice (wet/enclosure, pressure
disagreement >5%, blockage, empty tank, isolation, stuck open/closed). Terminal
STOP fencing; reserve pump tried at most once (verified failure only); cumulative
dose meters. `irr_pc_config_default/init/step/reset` + `irr_pc_selfcheck`.

### VC — `vc/vc_controller.{h,c}` (C11) (VC-T-001, VC-T-002)

Addressed valve with lease expiry, stale-renewal rejection, idempotent duplicate
renewal (absolute extension), sensorless operation, SENSOR/COIL fault distinction,
per-boot counters and two-slot persistent identity. `irr_vc_*` + `irr_vc_selfcheck`.

### PSU — `wc/psu/psu_controller.{h,cpp}` (C++17) (WC-T-005)

`irr::psu::PsuController`: two-step bring-up (Off→RailsUp→On), local protection
latch, CCU-loss grace, mains/battery policy, shutdown preserving the external PC
rail, update preserving rails. `irr_psu_selfcheck`.

### WC coordinator — `wc/ccu/wc_coordinator.{h,cpp}` (C++17) (WC-T-007, WC-T-008)

`CommissioningCoordinator` (inventory, serial binding, replacement preserving
history, re-arm), `DeviceSupervisor` (link supervision, conservative lease bound),
`WateringCoordinator` (PrepareVc→AwaitVcAck→StartPc→Delivering→StopRequested→
Isolating→Done/Aborted). `irr_wc_coordinator_selfcheck`. `DeviceSupervisor` is a
stateless façade over the `CommissioningCoordinator` inventory;
`WateringCoordinator` references both. Ownership and wiring are diagrammed in
[`ARCHITECTURE.md`](ARCHITECTURE.md) §8.4.

### Check coordinators — `wc/ccu/check_coordinator.{h,cpp}` (C++17) (WC-T-009)

`BootIntegrityCoordinator` (dependency-ordered checks, degraded scopes, deadlines,
no automatic hydraulic test) and `CheckRunCoordinator` (run IDs, BUSY, cancel +
verify-stop, incomplete-on-reboot, full planned list incl. skipped/unsupported).
C bridge in `check_run_c_api.{h,cpp}`.

### Watering loop — `wc/ccu/watering_loop.{h,cpp}` (C++17) (WC-T-008)

`WateringLoop` ties the schedule/moisture/manual decision primitives to the real
`WateringCoordinator`: up to 36 plan entries (`WateringEntry`, one per watering
destination — each VC plus each VC-less line, each with a `valve_index` for its
owning PC's line outlet), each carrying an optional `irr_recurrence_t` schedule
and an optional `irr_moisture_config_t` campaign. `step(now_us, epoch_s, feedback,
moisture, day_index)` claims a due schedule occurrence or dry-soil dose *only
after* the delivery is actually enqueued (at-most-once), then advances the
coordinator. `manualDeliver(...)` issues a one-shot request. Accessors:
`entryCount`, `entry`, `busy`, `accounted(destination)`, `schedulesClaimed`,
`dosesReleased`.

### WC API — `wc/api/wc_api.{h,c}` (C11) (WC-T-011)

`/api/v1` route handlers over the real primitives: status/devices, network
(`/network`, discovery-derived PC/VC inventory), telemetry (current + per-device
sensors), control, watering/schedule/lane/vc configuration, maintenance
(fill/blow-out/load), check-runs (via the C++ bridge), history telemetry/logs/
usage/export, updates, watering run status, and SSE resnapshot.
`irr_wc_api_init`, `irr_wc_api_routes`, `irr_wc_api_append_telemetry`,
`irr_wc_api_append_watering`, `irr_wc_api_get_watering_cfg`. Singleton host
state, with an optional `irr_wc_world_source_t` seam projecting the simulator's
world/topology/watering state.

---

## `sim/` (host only)

### `core/engine` — deterministic event engine (SIM-T-005)

`irr_engine_t` with bounded queue/trace, generation-tagged handles, zero-time
budget, pause/resume. `irr_engine_init/reset/schedule/advance/now/trace_equal`.

### `world/*` — physical models (SIM-T-006, FLT-T-002)

`HydraulicSystem` (closed path, mass-balance residual), `FaultInjector` (scoped
faults applied as model inputs), and `Tank/Pump/Valve/FlowMeter/Soil/Sensors/Pipe`
sub-models. Faults never rewrite firmware diagnosis flags.

### `scenario/*` — YAML schema + runner (SIM-F-002)

`irr::Config` (topology/profiles/observations), `irr::Scenario`
(inputs/assertions), `irr::parseConfig`/`irr::parseScenario` (strict),
`irr::runScenario` (timeline + assertion evaluation), `main` (CLI).

### `api/sim_api` — simulator `/api/v1` (SIM-F-001, SIM-T-008)

`irr_sim_api_init/tick/routes`: world ground truth, model edits, fault
inject/clear, execution control (pause/step/speed/reset), scenario run, topology
config. Host-only. Also hosts the sim↔WC bridge accessors
(`irr_sim_api_world_read/set_pump/set_valve/read_topology/read_watering_status`,
`irr_sim_api_set_watering_cfg_source`) and the live `WateringLoop` runtime
stepped from `irr_sim_api_tick`.
