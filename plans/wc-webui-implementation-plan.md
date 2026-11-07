# WC (TIS/FIS) Web UI — Detailed Implementation Plan

Status: **implemented** (see `docs/implementing.md` S30). This is the execution
companion to `plans/wc-webui-gap-plan.md` (the gap analysis + requirement trace).
Read that document first for the "why"; this one gives the "how" — exact files,
types, routes, data flow and validation per task, ordered so each task builds on
the previous one.

Product Web UI = `webui/` (port 8080); the simulator UI `testui/` (8081) is out
of scope. Backend = `controllers/wc/api/wc_api.c` (WC routes) +
`sim/api/sim_api.cpp` (host bridge) + `sim/world/rs485_network.{h,cpp}`
(RS-485 model).

---

## 0. Decisions (defaults; reject only with a reason)

| ID | Decision | Default |
|---|---|---|
| D1 | "Per-VC schedule/watering" (Req 3) is **not** in the input docs | Implement per-VC **configuration** (calibration, thresholds, valve resource) + keep schedule/watering at global and per-lane level. Per-VC schedule is out of scope unless re-requested. |
| D2 | PCs on the RS-485 bus | Model PCs as **discoverable bus nodes** (role=PC, serial, online) for discovery/count/status. Do **not** instantiate a full `irr_pc_t` core on the bus yet (pump/valve logic stays in the hydraulic sim). |
| D3 | Scope order | Part A (A1→A2→A5) is the MVP; then B1, A3/B4/B5, B6, B7, B8. |
| D4 | Network status surface | Add one new route `GET /api/v1/network`; keep `GET /api/v1/config/zones` backward-compatible. |
| D5 | Role-aware addresses | PCs get addresses `2..N`, VCs `0x10..0x2F` (plan §6). If too invasive, fall back to sequential addresses with role reported separately (still satisfies the UI). |
| D6 | Tank fullness source | Keep projecting from `topo.wc.tank_water_ml/tank_capacity_ml` (current model). Moving the raw source to the PC `LEVEL` sensor is a follow-up, not a blocker. |

---

## 1. Data-flow overview (what changes end-to-end)

```
SimTopology (WC/PCs/lines/VCs)  ──resync──▶  Rs485Network (one irr_bus_t:
                                             master + PC nodes + VC nodes)
                                                   │ snapshot()
                                                   ▼
                                    irr_wc_topology_t  (NEW: PCs + VCs w/ role,
                                    online, address, sensors)
                                                   │ read_topology()
                                                   ▼
        irr_wc_world_source_t (sim_api.cpp)  ──▶  wc_api.c handlers
                                                   │
                  ┌────────────────┬───────────────┼───────────────────┐
                  ▼                ▼               ▼                   ▼
        /devices (real)   /network (new)   /config/zones   /telemetry/current (+capacity/water)
                  │                │               │                   │
                  ▼                ▼               ▼                   ▼
             webui/*.js  dashboard + configuration/network + status card
```

---

## 2. Task list

### T1 — Message catalog: add device role to discovery (A1, D2)

**Files:** `shared/comm/message.h`, `shared/comm/codec.c`, `tests/unit/test_codec.c`.

**Changes.**
1. Add a role enum next to `irr_msg_type_t`:
   ```c
   typedef enum { IRR_DEV_ROLE_VC = 0, IRR_DEV_ROLE_PC = 1 } irr_dev_role_t;
   ```
2. Extend `irr_msg_hello_ack_t` (currently `{uint32_t serial}`) to
   `{uint32_t serial; uint8_t role;}` (still ≪ the 32-byte
   `IRR_CODEC_MAX_SIZE` budget, `codec.h:28`).
3. Update `irr_msg_payload_size()` and the `HELLO_ACK` pack/unpack branches in
   `codec.c` for the new field.
4. Add round-trip + size-budget assertions in `test_codec.c` (mirror the existing
   message vectors).

**Validation.** `ctest -R test_codec` (and the full `test_codec` target).

---

### T2 — RS-485 network: all PCs + VCs on one bus, role-aware discovery (A1/A4, D2/D5)

**Files:** `sim/world/rs485_network.h`, `sim/world/rs485_network.cpp`,
`shared/comm/discovery.{h,c}` (only if D5 address ranges are done).

**Changes.**
1. Add a role to `VcNode` (rename to `DevNode` if clearer) and a `std::vector` of
   PC nodes (or a unified node list with `role`).
2. In `Rs485Network::resync` (`rs485_network.cpp:35`):
   - Stop hard-coding `topo.pcs[0]`; iterate **all** `topo.pcs`.
   - Add each PC as a node (`serial` from `PcState::serial`, `role=PC`, `address`
     seed from `PcState::address`).
   - Add each VC of **every** PC's **every** line as a node (`role=VC`), keeping
     its `line_id`/`pc_id`/`vc_id` association.
3. In `runDiscovery` (`rs485_network.cpp:87`): send the master `HELLO`, collect
   `HELLO_ACK` serials **and roles**; assign addresses. For D5, assign PCs first
   from base `2` and VCs from base `0x10` (extend `irr_discovery_assign` with an
   `addr_base` parameter, default `IRR_LINK_ADDR_MIN`, `discovery.c:57`); for the
   fallback, keep sequential addresses and just record role.
4. `snapshot()` (`rs485_network.cpp:349`) fills the **new** topology struct (T3),
   including PC `online` (discovered && `!PcState::fault_rs485`) and per-VC
   `online`/`open`/`address`.

**Validation.** Extend `tests/unit/test_rs485_network.cpp`:
- multi-PC fixture → PCs and VCs from all PCs discovered;
- `fault_rs485` on a PC → that PC `online=false`; duplicate-serial still handled.

---

### T3 — WC topology struct: add PCs + role + address (A1)

**Files:** `controllers/wc/api/wc_api.h`.

**Changes.** In `wc_api.h`, add above `irr_wc_topology_t`:
```c
#define IRR_WC_MAX_PCS 4u
typedef struct {
    uint8_t id; char serial[16]; bool online; uint8_t address;
} irr_wc_pc_t;
```
Extend `irr_wc_topology_t` with `uint8_t pc_count; irr_wc_pc_t pcs[IRR_WC_MAX_PCS];`
and add `uint8_t address;` to `irr_wc_vc_t` (`wc_api.h:50-56`).

**Validation.** Compile `irr_wc_api` + `irr_sim_api`; no size regressions.

---

### T4 — WC routes: real `/devices` + new `/network` (A1/A5, D4)

**Files:** `controllers/wc/api/wc_api.c` (`handle_devices` at `:293`,
`handle_config_zones` at `:1251`, route table at `:1484`).

**Changes.**
1. Rewrite `handle_devices` to read the topology via `wc_read_topology()`
   (`wc_api.c:113`) and emit real `{"id":"pc","online":..}` / `{"id":"vc","online":..}`
   entries plus a `found` count (do not fabricate `online:true`).
2. Add `GET /api/v1/network` returning:
   ```json
   { "bus":"ok|degraded|fault",
     "pc_count":N, "vc_count":M,
     "pcs":[{"id","serial","online","address"}],
     "vcs":[{"id","serial","line","online","open","address"}] }
   ```
   `bus` = `fault` when WC `fault_rs485`, else `degraded` when any node offline,
   else `ok`. Buffer ≥ 8 KiB (`handle_config_zones` already uses 8192).
3. Register `{"GET","/api/v1/network",handle_network}` in `g_routes`.
4. Keep `/config/zones` unchanged in shape (optional: also emit `address`).

**Validation.** Extend `tests/integration/test_wc_api.c` (no source → stub) and
`test_wc_sim_bridge.c` (source → real counts) to assert the new route.

---

### T5 — Tank capacity + fullness (A2)

**Files:** `controllers/wc/api/wc_api.h`, `sim/world/wc_projection.cpp`,
`controllers/wc/api/wc_api.c` (`handle_telemetry_current` at `:637`),
`webui/js/components/status-card.js`, `webui/js/i18n.js`.

**Changes.**
1. Add `int64_t capacity_ml; int64_t water_ml;` (or `int32_t` scaled) to
   `irr_wc_world_t` (`wc_api.h:38`).
2. In `projectWcView` (`wc_projection.cpp:14`) set both from
   `topo.wc.tank_capacity_ml/tank_water_ml`, keeping `capacity_valid = cap > 0`.
3. Emit `capacity_ml`/`water_ml` from `handle_telemetry_current`.
4. Render "Capacity: 50 000 ml" and "Fullness: 92%" in `renderStatusCard`
   (`status-card.js:19-23`) with new `i18n` keys (`tank_capacity`, `tank_fullness`).

**Validation.** Extend `tests/unit/test_simui_wc_projection.cpp` (projection
carries absolute volumes) and `test_wc_api.c` (route emits them).

---

### T6 — Web UI network/connection panel (A5)

**Files:** `webui/js/sections/configuration.js` (or new
`webui/js/sections/network.js` + `webui/index.html` nav), `webui/js/i18n.js`,
`webui/style.css`.

**Changes.** Fetch `/network` (or `/config/zones` + `/devices`); render:
- a bus-status line (`ok/degraded/fault`),
- "N PCs / M VCs found",
- per-PC and per-VC rows with `online`/`offline` classes (green only when
  `online`, otherwise LOST/UNKNOWN per plan §5.10). Reuse existing
  `status_online`/`status_offline` i18n keys.

**Validation.** Manual `file://` + a browser check; the C integration suite
covers the API, not the DOM.

---

### T7 — Per-device sensor readings (B1)

**Files:** `controllers/wc/api/wc_api.h` (extend `irr_wc_vc_t`),
`sim/world/rs485_network.cpp` (`snapshot`), `controllers/wc/api/wc_api.c`
(new `GET /api/v1/telemetry/devices`), `webui/*`.

**Changes.**
1. Add `int64_t light_lux; int64_t temp_mc; int64_t moisture_pct; int64_t pressure_pa;`
   (+ validity flags) to `irr_wc_vc_t` (`wc_api.h:50`).
2. Fill from `VcState` (`topology.h:40-52`) in `snapshot()`.
3. Add `GET /api/v1/telemetry/devices` returning per-VC sensor snapshot.
4. Render on Dashboard/Diagnostics.

**Validation.** `test_rs485_network.cpp` (snapshot carries sensors);
`test_wc_sim_bridge.c` (route returns them).

---

### T8 — Per-VC configuration (A3 + B4/B5)

**Files:** `controllers/wc/api/wc_api.h/.c`, new `webui/js/components/vc-config.js`.

**Changes.**
1. Add a bounded per-VC config struct keyed by serial (max `IRR_WC_MAX_PCS *
   IRR_WC_MAX_LINES * IRR_WC_MAX_VCS_PER_LINE` is too large — cap at e.g. 32 VCs
   to honor the system bound `system.md:10`): calibration factors, valve resource
   counters (cycles / open-µs), tolerance/alarm/diagnostic thresholds.
2. Add `GET/POST /api/v1/config/vc` (subset-patch, `serial` in body, POST-only,
   validation mirroring `handle_config_watering_post` at `wc_api.c:907`).
3. Add the Configuration UI card; populate from `/config/zones` + `/config/vc`.
4. (B5) Optionally add `GET/POST /api/v1/config/settings` for WC/PSU tolerance
   values; WiFi provisioning stays deferred (`docs/blocked-features.md`).

**Validation.** `test_wc_api.c` (round-trip + validation + unknown serial → 404).

---

### T9 — Watering history + usage statistics (B6)

**Files:** `shared/data/history.h` (add channel), `controllers/wc/api/wc_api.c`,
`webui/js/sections/history.js`.

**Changes.**
1. Add `IRR_HISTORY_CH_WATERING` channel (or encode lane/volume in the existing
   `event` channel value) — prefer a new channel for clean querying
   (`history.h:43-45`).
2. Record a watering operation on delivery completion (lane/VC, requested vs
   measured µl, outcome) and append usage aggregation (`GET
   /api/v1/history/usage`) over the retained ring.
3. Render in History.

**Validation.** `test_history.c` (new channel), `test_wc_api.c` (usage query).

---

### T10 — Fill / blow-out / load operations (B7)

**Files:** `controllers/wc/api/wc_api.c` (+ `wc_api.h` for a host `irr_maintenance_t`
instance), `sim/api/sim_api.cpp` (forward to the sim if needed), `webui/*`.

**Changes.**
1. Add a file-scope `irr_maintenance_t` to the WC singleton (or bridge to the
   sim's maintenance state); `irr_maint_init` at `wc_api_init`.
2. Add `POST /api/v1/maintenance/fill|blowout|load` + `GET /api/v1/maintenance`
   using `irr_maint_begin/apply/end` (`maintenance.h:53-63`), gated on exclusive
   maintenance ownership (plan §7.4).
3. Render a Maintenance control in the Web UI.

**Validation.** `test_wc_api.c` (begin/apply/end + busy/ownership), reuse
`test_maintenance.c` for the primitive.

---

### T11 — Wire WateringLoop into the live HTTP surface (B8)

**Files:** `controllers/wc/api/wc_api.c`, `sim/api/sim_api.{h,cpp}`,
`controllers/wc/ccu/watering_loop.{h,cpp}`.

**Changes.**
1. Instantiate a `WateringLoop` (host-only, in the sim process) fed by the current
   `config/watering` + `config/schedule` + `config/lanes` values (translated to
   `WateringEntry` `irr_recurrence_t` + volume).
2. Call `WateringLoop::step(...)` from `irr_sim_api_tick()` (or a WC tick hook) so
   due occurrences actually enqueue deliveries through the RS-485 network.
3. Expose run state (active, next occurrence, accounted volume) via `/network`
   or a new `GET /api/v1/watering/status`.

**Validation.** Extend `test_watering_loop.cpp` and add a bridge integration test
proving a configured schedule produces an OPEN on the right VC.

---

## 3. Suggested execution order

MVP (satisfies the 5 requested behaviors): **T1 → T2 → T3 → T4 → T5 → T6**.
Follow-ups: **T7 → T8 → T9 → T10 → T11** (each is independently shippable).

---

## 4. Validation plan (run before considering any task done)

```sh
cmake --preset sim && cmake --build --preset sim
ctest --test-dir build/host --output-on-failure --no-tests=error
cmake --preset target && cmake --build --preset target   # no new symbols leak into target ELFs
```

New/extended tests to add per task (see each task's Validation):
`test_codec.c`, `test_rs485_network.cpp`, `test_simui_wc_projection.cpp`,
`test_wc_api.c`, `test_wc_sim_bridge.c`, `test_history.c`, `test_watering_loop.cpp`.

Constraint: all new sim/bridge code must remain **host-only** — verify no
`Rs485Network`/new-route symbols appear in any target ELF (same gate as S28/S29,
`docs/implementing.md`).

---

## 5. Risks and notes

- **Address range (D5)** touches shared `discovery.c`; if it risks regressing the
  S06 discovery tests, use the D5 fallback (sequential addresses + role field).
- **Backward compatibility:** keep `/config/zones`, `/config/lanes`,
  `/telemetry/current` field-additive; do not rename existing keys.
- **"Max 32 VC"** system bound (`system.md:10`) is not enforced by the host
  bridge today; enforce it in T2/T3 (cap VCs at 32 across all PCs).
- **Tank source** (D6) — the raw `LEVEL` sensor is on the PC (`pc.md:15`); the
  current projection uses WC `tank_*` fields. Acceptable for now; note it as a
  follow-up in `docs/blocked-features.md` if desired.
- **T11 is the largest task**; it depends on T1/T2/T4 and is safe to defer behind
  the other follow-ups.

## 6. Open questions (defaults chosen in §0; no action needed unless overridden)

- Should per-VC schedule/watering (literal Req 3) be implemented despite not being
  in the input docs? (Default: no — D1.)
- Should full `irr_pc_t` cores run on the RS-485 bus? (Default: no — D2.)
