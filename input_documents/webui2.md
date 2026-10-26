# TIS Web FrontEnd — Consolidated Web UI Specification (`webui2.md`)

This document supersedes `webui.md` and the drafts `ui_draft.md` / `web ui
draft.pdf`, and extends them with the simulator Web UI (`simui.md`). It is the
single, function-complete description of the Web interfaces for the automatic
watering system, organized so that **every function** of the system (WC, PC, VC,
watering, diagnostics, self-test, maintenance, history, updates) is reachable
from the UI.

---

## 1. Purpose and scope

| UI | Served by | Port | Audience |
| --- | --- | --- | --- |
| **Product Web UI ("TIS Web FrontEnd")** | `sim_wc_server` → `webui/` | 8080 | End user: monitor, configure, control and maintain the watering system |
| **Simulator Web UI** | `sim_wc_server` → `testui/` | 8081 | Developer / tester: edit the simulated device topology and inject faults |

Both listeners share one in-memory model (the sim↔WC bridge), so a change made in
the simulator UI is immediately visible through the product API and vice-versa.

No user password is required (simplified access control, plain HTTP).

---

## 2. Platforms and non-functional requirements

- Targets: desktop browsers, mobile devices, tablet interfaces (responsive).
- Real-time updates via Server-Sent Events (`GET /api/v1/events`).
- Accessibility compliance (semantic HTML, ARIA labels, keyboard navigation).
- Color-coded statuses: `OK`/green, `Wrn`/yellow, `Err`/red; a link/device state
  must never show stale green — unknown/lost states are non-green.
- No `PUT`/`DELETE`; all mutations are `POST`, identifiers in the JSON body or
  query string, never in the path (see `plans/API.md` §3).

---

## 3. Information architecture

Single-page application with the following sections (top navigation):

```
Dashboard · Control · Watering · Diagnostics · Configuration · Maintenance · History · System Checks · Updates
```

| Section | Primary function(s) | Key API routes |
| --- | --- | --- |
| Dashboard | System/device status, telemetry, log | `status`, `devices`, `telemetry/current`, `telemetry/devices`, `network`, `history/logs`, `events` |
| Control | Mode, pump, valves (manual) | `control`, `control/mode`, `control/pump`, `control/valves` |
| Watering | Mode + schedule + lanes (global) | `config/watering`, `config/schedule`, `config/lanes`, `watering/status` |
| Diagnostics | Health, sensors, RS-485 link state, exchange stats, errors | `network`, `telemetry/devices`, `history/logs?channel=event`, `history/telemetry` |
| Configuration | Networks/zones, per-VC config, controller settings | `config/zones`, `config/vc`, `config/settings` |
| Maintenance | Tank fill / blow-out / load | `maintenance`, `maintenance/fill`, `maintenance/blowout`, `maintenance/load` |
| History | Irrigation history, usage statistics, export | `history/logs`, `history/usage`, `history/telemetry`, `history/export` |
| System Checks | Self-test scenarios (min/medium/max) | `check-runs`, `check-runs/cancel` |
| Updates | Firmware update WC/PC/VC | `updates/begin`, `updates/chunk`, `updates/activate` |

The five legacy sections (Dashboard, Control, Diagnostics, Configuration,
History) remain; **Maintenance**, **System Checks** and **Updates** are promoted
from being buried inside Diagnostics/Configuration into first-class sections so
the maintenance, self-test and firmware functions are not hidden.

---

## 4. Screen specifications

### 4.1 Dashboard

Reconstructed from `web ui draft.pdf` page 1 (the draft sketch) and
`ui_draft.md` Screen A.

```
┌──────────────────────────────────────────────────────────────────────┐
│ TIS Web FrontEnd          [ ⇔ conn ]  [ 21/07/23 ]  [ 11:30 ]        │
├──────────────────────────────────────────────────────────────────────┤
│ Connection status:                                                   │
│    ⇔ normal        ⇔⚠ warning        ⇔✕ error                         │
│ Device status:      ✔ OK    ⚠ Wrn    ✕ Err                           │
├──────────────────────────────────────────────────────────────────────┤
│  ┌────────────────────────────────────────────────────────────────┐  │
│  │  ✔ OK  │  15d  │ 🔋 68% │  7d  │ 🔋 98% │                      │  │
│  ├────────────────────────────────────────────────────────────────┤  │
│  │  ⏲ 750 mmHg    💧 92%    ☀ 400 lk    🌡 21 °C                  │  │
│  └────────────────────────────────────────────────────────────────┘  │
├──────────────────────────────────────────────────────────────────────┤
│ LOG                                                                   │
│  20/07/23 18:00  Lane #1              250 ml   OK                     │
│  20/07/23 18:02  Lane #2              250 ml   OK                     │
│  20/07/23 18:05  Lane #3              250 ml   OK                     │
│  20/07/23 18:08  Lane #4 (1,2,3,4…)   326 ml   OK                     │
│  [scrollable container — "show more" pages via cursor]                │
├──────────────────────────────────────────────────────────────────────┤
│  [⚙ Change setting]   [📄⚙ Extended debug info]   → separate pages    │
├──────────────────────────────────────────────────────────────────────┤
│ FOOTER: 21/07/23 11:30                                                 │
└──────────────────────────────────────────────────────────────────────┘
```

**Header bar** — brand text (left); three controls at top-right: a connection
widget (`⇔`, green when ok), the date box, and the time box. The draft uses a
double-arrow glyph for connection state with three variants: plain grey arrows
(normal), arrows with a yellow triangle (warning), arrows with a red X (error).
Device status is the three-state `✔ OK` / `⚠ Wrn` / `✕ Err` indicator. Timestamp
format is `DD/MM/YY` + `HH:MM`.

**Status card** — two rows of gauges:

| Gauge | Draft value | Source | Notes |
| --- | --- | --- | --- |
| Overall status | `✔ OK` | `status` (`degraded`, `ok`) | green check when healthy |
| Uptime | `15d` | `telemetry/current.uptime_s` | formatted `d`/`h` |
| Battery (main) | `68%` 🔋 | `battery_pct` | progress bar; `null` → "—" |
| Reserve / second gauge | `7d` / `98%` 🔋 | WC `PSU` `ACC` + `battery_pct` | second battery gauge |
| Pressure | `750 mmHg` ⏲ | PC `PRESS` sensors | `null` → "—" |
| Tank / usage | `92%` 💧 | `capacity_pct` + `capacity_ml`/`water_ml` | % + absolute ml/L |
| Illuminance | `400 lk` ☀ | VC `light_lux` | |
| Ambient temperature | `21 °C` 🌡 | PC/VC `temp` | |

The draft's two gauge pairs (`15d`/`68%` and `7d`/`98%`) are rendered as two
battery/reserve gauges; `750 mmHg`, `92%`, `400 lk`, `21 °C` are pressure,
tank/usage, illuminance and ambient temperature.

**Extended debug panel** — the draft places two icon buttons in the bottom row:
a gear (`⚙` — "Change settings", → Configuration) and a document-with-gear
(`📄⚙` — "Extended debug info", → Diagnostics). Both are
"go to separate page" navigation actions; the debug view expands/collapses
detailed debug data.

**Log section** — recent event/watering log (`GET /api/v1/history/logs`),
scrollable, status color-coded, cursor-based paging.

---

### 4.2 Control

Manual operation of actuators and mode selection.

- **Mode selector** — `AUTO` / `SLAVE` / `TEST` (`GET/POST /api/v1/control/mode`).
  - `AUTO`: autonomous watering by schedule/moisture.
  - `SLAVE`: executor mode, driven by WC commands over RS-485.
  - `TEST`: direct actuator control, diagnostic algorithms partly disabled.
- **Pump control** — run/stop (`POST /api/v1/control/pump`), shows `running`
  and `available` (pump fault → unavailable).
- **Valve control** — per line valve open/close (`POST /api/v1/control/valves`),
  shows `id`, `open`, `available` (line break → unavailable).
- **Watering run state** — live `active`, accounted volume, doses released
  (`GET /api/v1/watering/status`).

---

### 4.3 Watering (Watering Configuration)

Reconstructed from `web ui draft.pdf` page 2 and `ui_draft.md` Screen B.

```
┌───────────────────────────────────────────────────────────────────────┐
│ TIS Web FrontEnd           [ ⇔ back ]  [ 21/07/23 ]  [ 11:30 ]        │
├────────────────────────────────────────────┬──────────────────────────┤
│  WATERING TYPES                            │  [ AUTO ]  (valve icon)  │
│   ○ Humidity-maintenance watering          ├──────────────────────────┤
│       [ 40% ]  cup                         │  Line#1       [HELP ❓]  │
│       Maintain 40% humidity                │   ┌────────────────────┐ │
│   ● Portion watering. Volume per flower.   │   │ [40%]  ⏲   V01     │ │
│       [ 50 ml ] cup                        │   ├────────────────────┤ │
│       Water 50 ml each                     │   │ [20ml] ⏲ 18:05 🪴4 │ │
│       * icon shows the flower count        │   │        V02         │ │
│                                            │   └────────────────────┘ │
├────────────────────────────────────────────┤                          │
│  HELP                                      │  Line#2       [HELP ❓]  │
│   popup with text description of the       │   [15ml] ⏲ 18:05  🪴8    │
│   type, period, etc.                       │                          │
├────────────────────────────────────────────┤                          │
│  TIME / PERIOD                             │   [ reserved / help ]    │
│   Humidity-maintenance only:               │                          │
│      🌙 night   🌗 day   ☀ all day         │                          │
│   Portion only:      time  ⏲ 18:05         │                          │
│   Portion only, if < 1/day:                │                          │
│      1 time per N days   📅 1/2            │                          │
└────────────────────────────────────────────┴──────────────────────────┘
```

The draft shows **per-line cards that contain one sub-card per VC valve**
(Line#1 → V01, V02; Line#2 → one valve). Each VC sub-card shows the watering
quantity (cup icon: `%` humidity target in maintenance mode, or `ml` in portion
mode), the scheduled time (clock icon), and the plant count (plant icon +
number). The screen is drawn with a green accent colour; the top-right `⇔` is the
back/navigation control.

- **Watering mode selector** — mutually exclusive radio buttons backed by
  `GET/POST /api/v1/config/watering`:
  - `maintenance`: editable `humidity_target_pct` (0–100).
  - `portion`: editable `portion_ml` (> 0), plus a plant-count icon.
- **Schedule settings** — `GET/POST /api/v1/config/schedule`:
  - `period` (`night` 22:00–06:00, `day` 06:00–22:00, `allday`) — applies to
    maintenance mode.
  - `start_time` (`HH:MM`) — applies to portion mode.
  - `frequency_times` / `frequency_per_days` (both ≥ 1) — portion mode when less
    than once per day.
- **Lane cards** — grouped by PC output line; each line holds one sub-card per VC
  valve (`V01`, `V02`, …) showing quantity, time and plant count, backed by
  `GET/POST /api/v1/config/lanes` (`id`, `valve` `V01..`, `volume_ml`, `time`,
  `status` `ok|partial|full`) and the discovered VC inventory
  (`config/zones`, `telemetry/devices`). Plant counts come from the VC/zone
  topology (one VC may feed a group of flowers).
- **Mode / actuator strip** — `AUTO`/`SLAVE`/`TEST` badge plus the valve state
  icon at the top of the right column (`control`).
- **Help popovers** — contextual help (mode description, period explanation,
  best practices), per section and per line.

---

### 4.4 Diagnostics

System health, sensor readings, communication status and errors.

- **Device inventory & network** — `GET /api/v1/devices` (PC/VC found counts),
  `GET /api/v1/network` (`bus: ok|degraded|fault`, per-PC and per-VC
  `id/serial/line/online/open/address`).
- **RS-485 link state** — per-device connection state with a link-state
  dimension (`UNKNOWN / ONLINE / SUSPECT / LOST / RECONCILING`); never stale
  green. Exchange statistics: CRC errors, retries, last-valid-response age
  (`system.md` §5 exchange statistics).
- **Sensor readings** — `GET /api/v1/telemetry/devices` (per-VC
  `light_lux`, `temp_mc`, `moisture_pct`, `pressure_pa`, with validity flags).
- **Per-controller health** — WC/PC/VC fault flags:
  - WC peripheral faults: RS-485, config flash, OLED, buzzer.
  - PC faults: leak, config storage, pump, valve, water meter, RS-485.
  - VC faults: valve, pressure sensor, temperature sensor, light sensor.
- **Error logs** — `GET /api/v1/history/logs?channel=event`.
- **Telemetry history chart** — `GET /api/v1/history/telemetry` (bucketed).
- **Debug data** — target of the Dashboard "go to separate page" link.

---

### 4.5 Configuration

- **Networks / zones** — `GET /api/v1/config/zones`: read-only network/VC tree
  (per line: discovered VCs with `serial`, `online`, `open`). Full topology
  editing (add/remove/rename networks, replace VCs, reassign functions per
  `system.md` §4.4) lives in the Simulator UI (§6); the product UI shows the
  resulting tree.
- **Per-VC configuration** — `GET/POST /api/v1/config/vc` (keyed by serial, ≤ 32
  entries): calibration gain/offset, valve resource counters
  (`valve_cycles`, `valve_open_us`), `tolerance_pct`, `alarm_pct`,
  `diag_pressure_low/high`. Edited in the diagnostic configuration mode.
- **Controller settings (diagnostic mode)** — `GET/POST /api/v1/config/settings`:
  tolerance/alarm setpoints, calibration characteristics, diagnostic limits for
  WC `CCU`/`PSU`, and precise timing characteristics (poll periods, timeouts,
  delays) per `system.md` §7. WiFi SSID/password provisioning is explicitly
  deferred (see `docs/blocked-features.md`).

---

### 4.6 Maintenance

Tank and hydraulic-line maintenance operations (`pc.md` §3).

- **Status** — `GET /api/v1/maintenance`: `capacity_ul`, `available_ul`,
  `commissioned_ul`, current op, `ready_for_power_off`, `empty_tank_fault`.
- **Fill** — `POST /api/v1/maintenance/fill` (bounded fill; `409` when busy).
- **Blow-out** — `POST /api/v1/maintenance/blowout` (air purge before dismantling
  the hydraulic mains).
- **Load** — `POST /api/v1/maintenance/load` (tank refill).

---

### 4.7 History

- **Irrigation history** — `GET /api/v1/history/logs?channel=watering` (per-lane /
  per-operation records with requested vs measured volume and outcome).
- **Water usage statistics** — `GET /api/v1/history/usage`
  (`total_ml`, `count`, `min_ml`, `max_ml`, `mean_ml`).
- **Event logs** — `GET /api/v1/history/logs?channel=event`.
- **Telemetry history** — `GET /api/v1/history/telemetry` (bucketed chart).
- **Export** — `GET /api/v1/history/export?format=csv|json` (bounded to the
  retained ring; streaming export deferred with SD-backed history).

---

### 4.8 System Checks (self-test)

Drives the self-test scenarios (`system.md` §5): minimal (WC only), medium
(WC+PC+VC), maximum (electronics, sensors, RS-485 load test, hydraulics).

- **Run** — `POST /api/v1/check-runs` with a chosen check list (`{"checks":[1,2,3]}`).
- **Status** — `GET /api/v1/check-runs` (`run_id`, `status`, `planned`, `results`
  with `pass/skipped/supported`).
- **Cancel** — `POST /api/v1/check-runs/cancel`.

The UI maps each self-test stage to a check id and renders the result matrix
(electronics/power, electronics/sensors, communication, hydraulics).

---

### 4.9 Updates

Firmware update for WC/PC/VC (`system.md` §7).

- `POST /api/v1/updates/begin` (`role`, `version`, `length`, `hash`) → staging.
- `POST /api/v1/updates/chunk` (raw image bytes).
- `POST /api/v1/updates/activate` (finalize + activate).
- UI: role picker (WC/PC/VC), firmware file input, upload progress, hash
  verification result, activate/cancel.

---

## 5. State model (single source of truth)

Consolidated from `ui_draft.md` §3 and `plans/API.md`; the product UI reads
projected state, the simulator UI owns the physical topology.

```jsonc
{
  "system": {
    "status": "ready", "degraded": false, "time_valid": true,
    "uptime_s": 0, "battery_pct": 68, "flow_ml_min": 750,
    "capacity_pct": 92, "capacity_ml": 46000, "water_ml": 46000
  },
  "network": {
    "bus": "ok", "pc_count": 1, "vc_count": 2,
    "pcs": [{ "id": 1, "serial": "PC-0001", "online": true, "address": 2 }],
    "vcs": [{ "id": 1, "serial": "VC-0001", "line": 1, "online": true,
              "open": false, "address": 3 }]
  },
  "control": {
    "mode": "auto", "pump": { "running": false, "available": true },
    "valves": [{ "id": 1, "open": false, "available": true }]
  },
  "watering": { "mode": "portion", "humidity_target_pct": 40, "portion_ml": 50 },
  "schedule": { "period": "allday", "start_time": "18:05",
                "frequency_times": 1, "frequency_per_days": 1 },
  "lanes": [{ "id": 1, "valve": "V01", "volume_ml": 20, "time": "18:05",
              "status": "partial" }],
  "vc_config": [{ "serial": "VC-0001", "calib_gain": 1.0, "calib_offset": 0,
                  "valve_cycles": 0, "valve_open_us": 0,
                  "tolerance_pct": 5, "alarm_pct": 10,
                  "diag_pressure_low": 0, "diag_pressure_high": 0 }],
  "maintenance": { "op": "none", "ready_for_power_off": false,
                   "empty_tank_fault": false }
}
```

---

## 6. Simulator Web UI (port 8081)

Two-panel layout, per `simui.md`:

- **Left panel — device tree** (WC → PCs → lines → VCs) with add/remove VC
  controls. Default seed: one WC, one PC, four lines with 2/1/1/0 VCs.
- **Right panel — selected object's properties**:
  - **WC**: irrigation status, date/time, schedule (`start_min`, `duration_min`),
    tank `water/capacity ml`, peripheral fault flags (RS-485, config flash, OLED,
    buzzer).
  - **PC**: serial, RS-485 address, pump on/off, pressure setpoint, fault flags
    (leak, config storage, pump, valve, water meter, RS-485).
  - **Line**: valve open/closed, hydraulic break fault.
  - **VC**: light/temperature/moisture readings, derived pressure, fault flags
    (valve, pressure sensor, temperature sensor, light sensor).
- **Toolbar** — pause/step/reset/speed, physical-simulation toggle, save/load
  topology, scenario run.
- **Fault injection** — per-object fault flags (direct) plus scoped injection
  (`POST /api/v1/faults`).

Routes: `GET /topology`, `POST /topology/{wc,pc,line,vc,vc/add,vc/remove,save,load,settings}`,
`GET /world`, `POST /world`, `POST /faults`, `POST /control`, `GET /engine`,
`POST /scenarios/run` (see `plans/API.md` §2).

---

## 7. Function → UI coverage matrix

Every watering-system function is mapped to a UI element so the Web UI is
sufficient for all functions.

| # | Function (source) | UI element | Section | API route(s) |
| --- | --- | --- | --- | --- |
| 1 | System status / uptime / battery / flow / capacity (`webui.md`, `ui_draft.md`) | Status card | Dashboard | `telemetry/current` |
| 2 | Connection & device status OK/Wrn/Err (`ui_draft.md`) | Header indicators | Dashboard | `status` |
| 3 | Environmental conditions / sensor readings (`webui.md`, `vc.md`) | Status card + sensor panel | Dashboard / Diagnostics | `telemetry/devices` |
| 4 | Irrigation log (`ui_draft.md`) | Log list | Dashboard | `history/logs` |
| 5 | Extended debug info + navigation (`ui_draft.md`) | Debug panel | Dashboard | `events` |
| 6 | Mode selection AUTO/SLAVE/TEST (`pc.md` §4, `webui.md`) | Mode selector | Control | `control/mode` |
| 7 | Manual pump control (`webui.md`) | Pump control | Control | `control/pump` |
| 8 | Manual valve control (`webui.md`) | Valve control | Control | `control/valves` |
| 9 | Watering mode humidity-maintenance / portion (`ui_draft.md`, `system.md` §6) | Mode selector | Watering | `config/watering` |
| 10 | Schedule period/time/frequency (`ui_draft.md`, `system.md` §6) | Schedule panel | Watering | `config/schedule` |
| 11 | Per-lane volume/time/status (`ui_draft.md`) | Lane cards | Watering | `config/lanes` |
| 12 | Live watering run state (`system.md` §6) | Run-state panel | Control / Watering | `watering/status` |
| 13 | Device discovery counts PC/VC (`system.md` §4.3) | Inventory panel | Diagnostics | `devices` |
| 14 | RS-485 network + per-device link status (`system.md` §5, `webui.md`) | Network panel | Diagnostics | `network` |
| 15 | Communication exchange statistics (`system.md` §5) | Network panel | Diagnostics | `network` |
| 16 | Per-controller fault flags (WC/PC/VC) (`wc.md`, `pc.md`, `vc.md`) | Health panel | Diagnostics | `telemetry/devices`, `network` |
| 17 | Error logs (`webui.md`) | Error log | Diagnostics | `history/logs?channel=event` |
| 18 | Zone configuration / network tree (`webui.md`, `system.md` §4.4) | Zones panel | Configuration | `config/zones` |
| 19 | Per-VC calibration / thresholds / resource (`wc.md` §3) | VC config | Configuration | `config/vc` |
| 20 | Controller tolerance/alarm/calibration/timing settings (`wc.md` §3, `system.md` §7) | Settings panel | Configuration | `config/settings` |
| 21 | Fill / blow-out / load operations (`pc.md` §3) | Maintenance panel | Maintenance | `maintenance/*` |
| 22 | Irrigation history + water usage statistics (`webui.md`) | History panels | History | `history/logs`, `history/usage` |
| 23 | Export functionality (`webui.md`) | Export controls | History | `history/export` |
| 24 | Telemetry history chart (`webui.md`) | Chart | History / Diagnostics | `history/telemetry` |
| 25 | Self-test scenarios min/medium/max (`system.md` §5) | Check runner | System Checks | `check-runs` |
| 26 | Firmware update WC/PC/VC (`system.md` §7) | Update panel | Updates | `updates/*` |
| 27 | Simulated topology / fault injection / engine control (`simui.md`, `sim.md`) | Simulator UI | testui (8081) | `topology/*`, `faults`, `control`, `engine` |

---

## 8. Component architecture

Frontend components (see `webui/js/components/`):

`header`, `status-card`, `debug-panel`, `log-list`, `watering-mode`,
`schedule`, `lane-control`, `vc-config`, `help-popover`, `chart`, plus section
controllers `dashboard`, `control`, `diagnostics`, `configuration`, `history`
and new `maintenance`, `system-checks`, `updates`.

Design notes (from `ui_draft.md` §Visual):

- Two-column grid on the dashboard, one-column cards on the configuration screen.
- Color-coded statuses (green/yellow/red).
- Bordered cards with subtle shadows; clean sans-serif typography; Russian labels.
- Date/time format `DD/MM/YY HH:MM`.
- Responsive via CSS Grid/Flexbox.

---

## 9. Notes on deferred / out-of-scope items

Kept here so the UI does not claim functions that are not yet implemented:

- WiFi provisioning / QR-link display — deferred (`docs/blocked-features.md`).
- SD-backed long-term history (100+ days) and streaming export — deferred.
- Multi-PC product-UI editing — future (`simui.md`); model reserves `kMaxPc = 4`.
- Target hardware bring-up (RS-485/UART drivers, OLED, buzzer, buttons) — deferred.
