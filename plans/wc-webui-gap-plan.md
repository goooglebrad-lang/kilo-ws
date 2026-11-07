# WC (TIS/FIS) Web UI — Gap and Unimplemented-Requirements Plan

Status: **implemented in S30** (see `plans/wc-webui-implementation-plan.md` and
`docs/implementing.md` S30). This document records (a) the gap analysis of the five
requested product-WebUI behaviors against the `requirements/input_documents/` requirements,
and (b) a sweep of the input documents for other requirements that were not yet
implemented in the project at the time of writing, with concrete next steps. It
supersedes nothing; it supplements `docs/API.md`, `docs/ARCHITECTURE.md` and
`docs/implementing.md`.

"FIS" in the request is the **TIS Web FrontEnd** (`requirements/input_documents/ui_draft.md:2`,
`webui/index.html:5`, `webui/js/i18n.js` brand string), served on port 8080 by
`apps/sim_wc_server` (the simulator UI `testui/` is on 8081 and is out of scope
here).

---

## 0. Current-state facts (verified)

- The product Web UI (`webui/`) is a classic-script single-page app with five
  sections: Dashboard, Control, Diagnostics, Configuration, History
  (`webui/index.html:27-54`).
- The WC backend (`controllers/wc/api/wc_api.c`) is a C11 fixed-route table
  (`wc_api.c:1484-1509`). Its physical/observed fields are projected from the
  simulator via the `irr_wc_world_source_t` seam (`wc_api.h:71-76`), filled in
  `sim/api/sim_api.cpp`.
- The WC learns the VC inventory by RS-485 discovery over a single simulated
  `irr_bus_t` (`sim/world/rs485_network.cpp`); PCs are **not** bus nodes and
  only `topo.pcs[0]` VCs are scanned (`rs485_network.cpp:47-59`).
- The `WateringLoop` C++ class exists and runs in headless scenarios
  (`controllers/wc/ccu/watering_loop.h`) but is **not** wired to the live HTTP
  surface (recorded in `docs/implementing.md` S29 outcome).

---

## 1. The five requested behaviors — mapping to input documents

| # | Requested behavior | Input-document evidence | Verdict |
|---|---|---|---|
| 1 | Show PCs and VCs found by search | `system.md:43` "Автоматический поиск … PC, VC"; `webui.md` Diagnostics → Communication status | **Confirmed** — must include PC |
| 2 | Tank capacity + fullness | `system.md:12` "Ёмкости с водой"; `ui_draft.md:65` "Usage Capacity"; `pc.md:15` LEVEL sensor; `pc.md:86` empty-tank by flow count | **Confirmed** (sensor lives on PC) |
| 3 | Configure schedule/watering per VC | `system.md:69` (system-level schedule/moisture); `ui_draft.md` (global + per-lane); `vc.md` (VC has no schedule); `wc.md:136` (per-VC calibration/thresholds/resource) | **Reframed** — see A3 |
| 4 | One RS-485 network for all PCs+VCs; one VC→one line | `system.md:25` "единая сеть RS-485"; `pc.md:41`; `sim.md:36`/`simui.md:4` (multi-PC is future) | **Confirmed** |
| 5 | Show RS-485 network + connection status of all PCs/VCs | `webui.md` Diagnostics → Communication status; `system.md:58` exchange statistics; `vc.md:28,65`; `pc.md:84-85`; plan §5.10 | **Confirmed** |

---

## Part A — the five FIS requirements

### A1. PC + VC discovery count (Req 1, Req 4)

**Gap.** Discovery exists but is VC-only and single-PC. `HELLO_ACK` carries only
a serial (`shared/comm/message.h:44`), so the WC cannot tell a PC from a VC.
`Rs485Network::resync` puts only `topo.pcs[0]` VCs on the bus
(`rs485_network.cpp:47-59`) and never adds PCs. `GET /api/v1/devices`
(`wc_api.c:293`) hardcodes `pc`/`vc` as `online:true`. The UI renders zone VC
serials only, no counts (`webui/js/sections/configuration.js:35-60`).

**Plan.**

1. Add a device-role field to `IRR_MSG_HELLO_ACK` (or a new `IRR_MSG_IDENTITY`)
   in `shared/comm/message.h` + `codec.c`, with golden-vector tests.
2. In `Rs485Network::resync`, add every PC (`topo.pcs[*]`) and every VC (all PCs'
   lines) as bus nodes on the single `irr_bus_t`, then run one discovery over the
   whole bus; report role in the snapshot.
3. Extend `irr_wc_topology_t` (`wc_api.h:57`) with a PC list (id/serial/online)
   plus per-line VC counts; fill from the discovery snapshot
   (`rs485_network.cpp::snapshot`).
4. Make `GET /api/v1/devices` report real discovered PC/VC counts and online
   state instead of the hardcoded stub.
5. Render "N PCs / M VCs found" on Dashboard/Configuration, driven by the above.

### A2. Tank capacity + fullness (Req 2)

**Gap.** `/api/v1/telemetry/current` exposes only `capacity_pct`
(`wc_api.c:637`); `projectWcView` computes the percent and discards
`tank_water_ml`/`tank_capacity_ml` (`sim/world/wc_projection.cpp:14-27`);
`irr_wc_world_t` carries no absolute volumes (`wc_api.h:38`). The Status Card
shows only "Usage capacity: 92%" (`status-card.js:22`). Note the raw level
source is the **PC** `LEVEL` sensor (`pc.md:15`), and empty-tank is also derived
from flow-meter count (`pc.md:86`); the current model stores tank volumes on the
**WC** state (`sim/world/topology.h:32-33`) — a modeling simplification.

**Plan.**

1. Add `capacity_ml` and `water_ml` (with validity) to `irr_wc_world_t`
   (`wc_api.h:38`) and populate them in `projectWcView` (`wc_projection.cpp`).
2. Emit both from `GET /api/v1/telemetry/current`; render capacity (ml/L) and
   fullness % in the Status Card.
3. (Follow-up) decide where the tank level is sourced: PC `LEVEL` over RS-485 vs
   WC flow-meter estimate, and make the projection reflect that source.

### A3. Per-VC configuration (Req 3 — reframed)

**Input-document reality.** There is **no** per-VC schedule or watering mode.
The docs specify: **global** watering mode + schedule (`system.md:69`,
`ui_draft.md`), **per-lane** volume/time per PC outlet (`ui_draft.md` Lane
Control), and **per-VC** configuration = calibration coefficients, valve
resource counters, tolerance/alarm/diagnostic thresholds, edited in a
"диагностическом настроечном технологическом режиме" (`wc.md:136`).

**Gap.** Global watering/schedule and per-lane volume/time exist
(`wc_api.c:888-1249`); per-VC configuration does not. Zones are read-only.

**Plan.**

1. Add a per-VC config store keyed by serial (bounded, no heap) holding
   calibration factors, valve resource counters (activation count / total-open
   time), and tolerance/alarm/diagnostic thresholds.
2. Add `GET/POST /api/v1/config/vc` (subset-patch, serial in body, POST-only)
   following the existing `config/watering` pattern.
3. Add a per-VC configuration UI in the Configuration section (new
   `webui/js/components/vc-config.js`).
4. Leave schedule/watering at the global + per-lane/zone level; do **not** invent
   per-VC schedules that the input documents do not require.

### A4. Single RS-485 network (Req 4)

**Gap.** A single `irr_bus_t` exists (`rs485_network.h:68`) and the one-VC→one-line
invariant holds structurally (a `VcState` lives inside one `LineState`). But PCs
are not on the bus, and only `pcs[0]` VCs are discovered, despite `kMaxPc = 4`
(`topology.h:21`) and `sim.md:36` reserving multi-PC.

**Plan.** Folded into A1 (items 2-3): one bus carrying all PCs and VCs; hydraulic
lines remain the VC→PC association. The "max 32 VC" system bound
(`system.md:10`) is not enforced in the host bridge and should be added to the
discovery/snapshot validation.

### A5. RS-485 network + connection status (Req 5)

**Gap.** `/api/v1/config/zones` already returns per-VC `online`/`open`, but the
UI ignores them (`configuration.js:51-54`). There is no per-PC status, no
aggregate RS-485 health, and no exchange statistics (`system.md:58`). The plan
§5.10 requires showing `LOST/UNKNOWN`, never a stale green.

**Plan.**

1. Extend `snapshot()`/`handle_config_zones` (or add `GET /api/v1/network`) to
   return bus status (`ok/degraded/fault`), per-PC `online`, and per-VC
   `online`/`open`/`address`.
2. Add a link-state dimension (`UNKNOWN/ONLINE/SUSPECT/LOST/RECONCILING`) and
   per-device exchange counters (CRC errors, retries, last-valid-response age).
3. Render a dedicated Network/Communication panel (or extend Diagnostics) showing
   per-PC and per-VC connection state, with non-green for LOST/UNKNOWN.

---

## Part B — other `requirements/input_documents` requirements not implemented

### B1. Environmental conditions / sensor readings in the FIS (not implemented)

**Source.** `webui.md` Dashboard "Environmental conditions"; Diagnostics "Sensor
readings"; `vc.md:18-19` (VC reports sensor readings over RS-485).

**Gap.** The WC `/api/v1` surface has no per-VC/PC telemetry route; only
battery/flow/capacity are exposed (`wc_api.c:637-674`). Light/temperature/
moisture/pressure are visible only in the simulator UI (`testui/`), not the
product UI.

**Plan.** Add `GET /api/v1/telemetry/devices` (per-PC/VC sensor snapshot from the
topology/network) and render it on Dashboard/Diagnostics.

### B2. Communication exchange statistics + load test (not implemented)

**Source.** `system.md:58` "собирать статистику обменов по информационным
каналам"; `system.md:65` "Нагрузочное тестирование каналов связи между WC, PC,
и всех VC".

**Gap.** No counters are surfaced; the check-run shell records pass/fail only
(`check_run_c_api.h`), no communication load test exists.

**Plan.** Add per-device exchange counters (see A5) and a communication load
check that exercises the bus budget (worst-case 288-byte frames, retries,
turnaround per plan §6).

### B3. Editable zone/network configuration (not implemented in the product UI)

**Source.** `webui.md` Configuration "Zone configuration"; `system.md:48`
"полное редактирование: изменение количества/типа сетей, замена VC,
переназначение функций".

**Gap.** Zones are read-only in `webui/`; full editing lives only in `testui/`
(simulator). The product UI cannot add/remove/rename networks or VCs.

**Plan.** Add product-UI zone editing routes + UI (or decide, per plan §7.3, that
network editing stays in the simulator UI and document the decision).

### B4. Per-VC configuration data (calibration / thresholds / resource) — see A3

Covered by A3. Kept here for completeness against `wc.md:136`.

### B5. Controller settings in diagnostic mode (not implemented / deferred)

**Source.** `wc.md:141` (WiFi SSID/password, tolerance/alarm thresholds,
calibration, diagnostic limits for CCU and PSU); `system.md:74-75`.

**Gap.** No settings routes; WiFi provisioning is recorded as deferred in
`docs/blocked-features.md`.

**Plan.** Add `GET/POST /api/v1/config/settings` for tolerance/calibration values;
keep WiFi provisioning explicitly deferred until the local interface / hardware
bring-up (link to `docs/blocked-features.md`).

### B6. Irrigation/watering history and water-usage statistics (not implemented)

**Source.** `webui.md` History "Irrigation history", "Water usage statistics";
`system.md:12` water accounting.

**Gap.** The history ring is generic telemetry (`(seq, channel, ts, value)`), with
no per-lane/per-operation watering records, no volume accounting, no usage
aggregation. The History section shows a telemetry chart + generic logs.

**Plan.** Add a watering-operation history channel (lane/VC, requested vs measured
volume, outcome) and a water-usage aggregation endpoint/UI.

### B7. Fill / blow-out / load operations (core exists, not wired to the UI)

**Source.** `pc.md:53` (продувка / загрузка operations over RS-485).

**Gap.** `shared/control/maintenance.h` exposes `irr_maint_*`, but there is no
HTTP route or WebUI control for fill/blow-out/load.

**Plan.** Add `POST /api/v1/maintenance/fill|blowout|load` routes + UI, forwarding
to the maintenance primitives and gated by exclusive maintenance ownership
(plan §7.4).

### B8. End-to-end scheduled/moisture watering wired to the live HTTP surface (not implemented)

**Source.** `system.md:69`; `docs/implementing.md` S29 "the schedule-driven watering
loop is not yet wired into the live HTTP surface".

**Gap.** `WateringLoop` runs only in headless scenarios; the WebUI
watering/schedule/lane configuration does not drive real deliveries over the
RS-485 network at runtime.

**Plan.** Wire the `WateringLoop` into the WC API tick so the configured
schedule/moisture entries actually enqueue deliveries through the
`WateringCoordinator` → RS-485 network, with the current config as the plan
source.

---

## Suggested execution order

1. A1 + A4 (PC/VC discovery over one bus) — unblocks A5 and B2.
2. A2 (tank capacity/fullness) — small, independent.
3. A5 + B2 (network/link status + exchange statistics).
4. B1 (per-device sensor readings).
5. A3 + B4 + B5 (per-VC config + controller settings).
6. B6 (watering history / usage statistics).
7. B7 (fill/blow-out/load).
8. B8 (wire WateringLoop to the live surface) — depends on A1/A3.

---

## Deferred / out of scope (see `docs/blocked-features.md`)

- WiFi provisioning through the local interface / QR-link display.
- SD-backed long-term history (100+ days) and streaming export.
- Target hardware bring-up (RS-485/UART LL drivers, OLED, buzzer, buttons).
- Multi-PC **UI** is future (`simui.md:4`); the model already reserves `kMaxPc=4`.
