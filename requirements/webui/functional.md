# UI — Functional Requirements (UI-F-xxx)

Scope: user-visible behavior of the product Web UI ("TIS Web FrontEnd"), served by
`sim_wc_server` on port 8080 from `webui/`. Sources: `requirements/input_documents/webui.md`,
`webui2.md` (supersedes `webui.md`), `ui_draft.md` + `web ui draft.pdf` (screen sketches),
reconciled against the implemented `webui/` (9 sections, S17/S24/S37) and `docs/API.md`.

Information architecture (single-page app, top navigation):

```
Dashboard · Control · Watering · Diagnostics · Configuration · Maintenance · History · System Checks · Updates
```

The cross-cutting requirements (UI-F-001…004) state the *target* UX; UI-F-005…013 state
each implemented section. Deferred functions are recorded at the end (§Deferred) and
owned by WC/FLS/SIM requirements, not duplicated here.

---

## Cross-cutting requirements

### UI-F-001 — Responsive zone-centric local UI  [priority: M · status: planned] {NEW}

The UI shall provide a responsive, zone-centric local interface showing current phase and queue, requested versus measured volume, tank availability, last/next dose, skip or inhibit reason, limits, and sensor/time freshness. It shall offer an explicit target picker, units, weekday controls, monthly day, plant count, and an effective schedule preview, without raw bitmasks or deceptive unsupported controls.

- **Origin:** GR-37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-37 · F14 · F15
- **Verify:** GS-38
- **Task:** GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-002 — Live operation state and freshness  [priority: M · status: planned] {NEW}

API and UI shall distinguish command acceptance, queued, starting, running, stopping, terminal and uncertain states with operation IDs and timestamps. Live views shall refresh within a declared UI budget and visibly mark expired or failed snapshots as stale/offline, so a browser disconnect never reports false current readiness.

- **Origin:** GR-38
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-38 · F38
- **Verify:** GS-39
- **Task:** GP-29
- **Evidence:** —
- **Deprecated by:** —

### UI-F-003 — Durable notifications and localization  [priority: S · status: planned] {NEW}

Local fault and maintenance notifications shall be durable and rate-limited, and optional remote notification failures shall not block control. The UI shall preserve English/Russian capability with a selector and complete safe-fallback labels, keeping fault condition, acknowledgement and clearance separate.

- **Origin:** GR-40
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-40
- **Verify:** GS-38
- **Task:** GP-39
- **Evidence:** —
- **Deprecated by:** —

### UI-F-004 — Nine-section product UI  [priority: M · status: implemented] {NEW}

The product UI shall expose nine sections (Dashboard through Updates) with per-zone irrigation cards, manual start/stop/abort, controller settings, and zone editing for add/remove/retype/replace/reassign. Supporting routes shall publish settings, zones, watering control, pump/power/stats, and network faults and exchange statistics.

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

---

## Section requirements (implemented, S17/S24/S37)

### UI-F-005 — Dashboard (status overview, gauges, log)  [priority: M · status: implemented] {NEW}

The Dashboard shall show system and device status (three-state OK/Wrn/Err), connection state, uptime, battery/reserve gauges, pressure, tank/usage, illuminance and ambient temperature from `status`, `telemetry/current` and `telemetry/devices`, plus a scrollable, cursor-paged irrigation/event log from `history/logs` and an "extended debug info" navigation into Diagnostics. Any missing sensor value shall render "—" (never a fabricated reading or stale green).

```
┌──────────────────────────────────────────────────────────────────────┐
│ TIS Web FrontEnd          [ ⇔ conn ]  [ 21/07/23 ]  [ 11:30 ]        │
├──────────────────────────────────────────────────────────────────────┤
│ Connection: ⇔ normal · ⇔⚠ warning · ⇔✕ error    Device: ✔OK ⚠Wrn ✕Err │
├──────────────────────────────────────────────────────────────────────┤
│  ✔ OK   │  15d   │ 🔋 68% │  7d  │ 🔋 98%                           │
│  ⏲ 750 mmHg   💧 92%   ☀ 400 lk   🌡 21 °C                          │
├──────────────────────────────────────────────────────────────────────┤
│ LOG                                                                  │
│  20/07/23 18:00  Lane #1              250 ml   OK                    │
│  20/07/23 18:02  Lane #2              250 ml   OK                    │
│  20/07/23 18:08  Lane #4 (1,2,3,4…)   326 ml   OK                    │
│  [scrollable — cursor paging]                                        │
├──────────────────────────────────────────────────────────────────────┤
│  [⚙ Change setting → Configuration]  [📄⚙ Extended debug → Diagnostics]│
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S24 · S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S24 · S37 · F14
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-006 — Control (mode, pump, valves, run state)  [priority: M · status: implemented] {NEW}

The Control section shall select `AUTO`/`SLAVE`/`TEST` via `control/mode`, run/stop the pump via `control/pump` (showing `running`/`available`), open/close per-line valves via `control/valves` (showing `open`/`available`), and show the live watering run state (active, accounted volume, released doses) from `watering/status`.

```
┌──────────────────────────────────────────────────────────────────────┐
│ CONTROL                                                              │
│  Mode:        (●) AUTO   ( ) SLAVE   ( ) TEST                        │
│  Pump:        [Run] [Stop]          state: running  available: yes   │
│  Valves:      Line1 [Open/Close] · Line2 [Open/Close] · …            │
│  Run state:   active: yes · accounted 120 ml · doses 2               │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F16 · F22
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-007 — Watering configuration (modes, schedule, lane/VC cards)  [priority: M · status: implemented] {NEW}

The Watering section shall select a mutually exclusive watering mode — humidity-maintenance (editable `humidity_target_pct` 0–100) or portion (editable `portion_ml`, plant count) — via `config/watering`; configure schedule period/time/frequency via `config/schedule`; and show per-line cards with one sub-card per VC valve (quantity, scheduled time, plant count) backed by `config/lanes` and the discovered `config/zones` tree. Contextual help popovers shall explain each mode and field.

```
┌───────────────────────────────────────────────────────────────────────┐
│ WATERING TYPES                            │ [ AUTO ]  (valve icon)     │
│  ○ Humidity-maintenance watering          │  Line#1          [HELP ❓] │
│      [ 40% ]  — maintain 40% humidity     │   ┌─────────────────────┐ │
│  ● Portion watering — volume per flower   │   │ [40%]  ⏲   V01      │ │
│      [ 50 ml ]  — water 50 ml each        │   ├─────────────────────┤ │
│      🌱 icon shows the flower count       │   │ [20ml] ⏲ 18:05 🪴4  │ │
│  HELP: popup with mode/period description │   │        V02          │ │
│  TIME/PERIOD                              │   └─────────────────────┘ │
│   humidity: 🌙 night · 🌗 day · ☀ allday  │  Line#2          [HELP ❓] │
│   portion:  time ⏲ 18:05                  │   [15ml] ⏲ 18:05 🪴8     │
│   portion <1/day:  1 time per N days 📅 1/2│                          │
└───────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F15 · F33
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-008 — Diagnostics (inventory, RS-485, sensors, faults, logs)  [priority: M · status: implemented] {NEW}

Diagnostics shall show device inventory and counts from `devices`, RS-485 link state per device (UNKNOWN/ONLINE/SUSPECT/LOST/RECONCILING) with exchange statistics (CRC errors, retries, last-valid-response age) from `network`, per-controller fault flags (WC/PC/VC), sensor readings from `telemetry/devices` (light, temperature, moisture, pressure with validity), error logs from `history/logs?channel=event`, and the bucketed telemetry history chart.

```
┌──────────────────────────────────────────────────────────────────────┐
│ DIAGNOSTICS                                                          │
│  Devices:        PC 1 · VC 2      Bus: ok                            │
│  RS-485:         VC-0001  ONLINE  (crc 0 · retries 0 · age 12 ms)    │
│  Faults:         WC: rs485 ✕ · PC: — · VC1: —                        │
│  Sensors:        VC1  light 400 lk · temp 21°C · moist 30%           │
│  Error log:      18:05  VC-0001  SENSOR fault                        │
│  Telemetry chart: [bucketed history]                                 │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F22
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-009 — Configuration (zones tree, per-VC, settings)  [priority: M · status: implemented] {NEW}

Configuration shall show the read-only network/zone tree from `config/zones` (per line: discovered VCs with serial/online/open); edit per-VC calibration and thresholds from `config/vc` (calib gain/offset, valve counters, tolerance/alarm, diag pressure limits); and edit controller settings from `config/settings` (tolerance/alarm setpoints, calibration, diagnostic mode, poll periods/timeouts). Full topology editing lives in the Simulator UI, not the product UI.

```
┌──────────────────────────────────────────────────────────────────────┐
│ CONFIGURATION                                                        │
│  Zones:  Line1 ─ VC-0001 (online, open) · VC-0002                    │
│          Line2 ─ VC-0003                                             │
│  Per-VC: serial VC-0001 · calib_gain 1.0 · tolerance 5% · alarm 10%  │
│  Settings: tolerance 5% · alarm 10% · diagnostic mode [on/off]       │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F21 · F33
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-010 — Maintenance (tank card, fill/blow-out/load)  [priority: M · status: implemented] {NEW}

Maintenance shall show tank status from `maintenance` (`capacity_ul`, `available_ul`, `commissioned_ul`, current op, `ready_for_power_off`, `empty_tank_fault`) and drive the exclusive bounded operations fill (`maintenance/fill`), blow-out (`maintenance/blowout`) and load (`maintenance/load`), returning `409` when busy.

```
┌──────────────────────────────────────────────────────────────────────┐
│ MAINTENANCE                                                          │
│  Tank:  capacity 46000 ml · available 46000 ml · commissioned 46000  │
│         ready_for_power_off: no · empty_tank_fault: no               │
│  Operations:  [Fill]  [Blow-out]  [Load]        current op: none     │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F36 · F37
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-011 — History (irrigation, usage, export)  [priority: M · status: implemented] {NEW}

History shall show irrigation records from `history/logs?channel=watering` (per-operation requested vs measured volume and outcome), water usage statistics from `history/usage` (`total_ml`, `count`, `min/max/mean_ml`), event logs, the telemetry history chart, and CSV/JSON export from `history/export` bounded to the retained ring.

```
┌──────────────────────────────────────────────────────────────────────┐
│ HISTORY                                                              │
│  Irrigation:  18:00  Zone1  250 ml (requested 250)  done            │
│               18:05  Zone2  326 ml (requested 330)  done            │
│  Usage:       total 576 ml · count 2 · mean 288 ml                   │
│  Export:      [CSV] [JSON]        (bounded to retained ring)         │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F20 · F39
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-012 — System Checks (self-test)  [priority: M · status: implemented] {NEW}

System Checks shall run the self-test scenarios (`check-runs` with a chosen check list, minimal/medium/maximum presets), show per-check status (`run_id`, `status`, `planned`, results with `pass/skipped/supported`) from `check-runs`, and cancel an in-flight run via `check-runs/cancel`, mapping each stage to a check id and a result matrix (electronics/power, electronics/sensors, communication, hydraulics).

```
┌──────────────────────────────────────────────────────────────────────┐
│ SYSTEM CHECKS                                                        │
│  Presets:   [Minimal]  [Medium]  [Maximum]   [Run]  [Cancel]         │
│  Results:   electronics/power: pass · sensors: pass                  │
│             communication: skipped · hydraulics: not run             │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F12
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

### UI-F-013 — Updates (firmware role picker, upload, activate)  [priority: M · status: implemented] {NEW}

Updates shall drive the firmware update workflow per role (WC/PC/VC): `updates/begin` (role, version, length, hash), `updates/chunk` (raw image bytes), `updates/activate`; with a role picker, firmware file input, upload progress, hash verification result, and activate/cancel.

```
┌──────────────────────────────────────────────────────────────────────┐
│ UPDATES                                                              │
│  Role:  (●) WC  ( ) PC  ( ) VC      [Choose file]  file.bin 4.0 KB   │
│  Progress:  ████████░░ 80%         hash: ✔ CRC-32 match              │
│  [Activate]  [Cancel]               status: staging                  │
└──────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S37
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S37 · F17
- **Verify:** test_wc_api
- **Task:** —
- **Evidence:** test_wc_api
- **Deprecated by:** —

---

## Deferred / out-of-scope (owned elsewhere, not UI requirements)

| Function | Owner |
| --- | --- |
| WiFi provisioning / QR-link display | `WC-T-016` (blocked: physical OLED/buzzer/button gates) |
| SD-backed long-term history (100+ days) + streaming export | `FLS-T-011`, `FLS-T-007` |
| Multi-PC product-UI editing | Simulator UI (`SIM-F-001`); model reserves `kMaxPc = 4` |
| Target hardware bring-up (RS-485/UART, OLED, buzzer, buttons) | `COM-T-004`, `WC-T-016` |
