# SIM — Functional Requirements (SIM-F-xxx)

Scope: user-visible simulation capabilities — the simulator Web UI (`testui/`,
port 8081), its two-panel topology/properties layout, per-object fault injection,
execution control, and the scenario/configuration runner. Sources:
`requirements/input_documents/simui.md`, `sim.md` §10, `webui2.md` §6, reconciled
against the implemented `testui/` (`js/tree.js`, `js/properties.js`, `js/app.js`)
and `sim/api`/`sim/world` (S18/S26/S29/S32/S39).

The simulator UI is the source of truth for the **physical** topology; the product
UI reads the projected result (see `SIM-T-008`).

---

### SIM-F-001 — Simulator web UI (two-panel testui)  [priority: M · status: implemented] {NEW}

The simulator shall expose a two-panel topology/properties web UI on port 8081: the left panel shows the device structure and connection layout, the right panel shows the properties of the object selected in the left panel. The UI shall support topology edits, VC add/remove, per-object fault injection, pause/step/reset/speed control, and strict fixture save/load.

```
┌──────────────────────────────────────────────────────────────────────────┐
│ SIMULATOR UI · testui (8081)                                             │
├─────────────────────────────┬────────────────────────────────────────────┤
│ DEVICE TREE (left)         │ PROPERTIES (right)                          │
│  ▼ WC                      │  WC                                        │
│   └─ PC-0001               │    irrigation status: running              │
│       ├─ Line 1            │    date/time: 21/07/23 11:30                │
│       │   ├─ VC-0001       │    schedule: 18:05 / 10 min                 │
│       │   └─ VC-0002       │    tank: 46000 / 50000 ml                   │
│       ├─ Line 2            │    faults: rs485 ✕ · flash · oled · buzzer  │
│       │   └─ VC-0003       │                                             │
│       ├─ Line 3            │                                             │
│       │   └─ VC-0004       │                                             │
│       └─ Line 4            │                                             │
│   [+ Add VC]               │                                             │
├─────────────────────────────┴────────────────────────────────────────────┤
│ TOOLBAR: [⏸ pause] [⏭ step] [↺ reset] [speed ▾] [phys ✓/✗] [save] [load] │
└──────────────────────────────────────────────────────────────────────────┘
```

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26 · S18
- **Verify:** test_simui_topology
- **Task:** —
- **Evidence:** test_simui_topology · test_simui_api · configs/simui_topology.json
- **Deprecated by:** —

### SIM-F-002 — Scenario runner + YAML schema  [priority: M · status: implemented] {NEW}

The simulator shall validate versioned YAML configuration and scenario files against strict schemas with duplicate-key detection, and execute them through a scenario runner with timeline actions, assertions, and defined CLI exit codes.

- **Origin:** S04
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S04 · S21
- **Verify:** test_config · test_scenario
- **Task:** —
- **Evidence:** test_config · test_scenario · sim/scenario/* · configs/{default,standalone,maximum}.yaml
- **Deprecated by:** —

### SIM-F-003 — Device tree and topology structure  [priority: M · status: implemented] {NEW}

The left panel shall display the simulated object structure as a selectable tree: a mandatory `WC`, one `PC` by default (extendable to more, model reserves `kMaxPc = 4`), four irrigation lines per PC, and 0–30 `VC`s per line. The default seed shall be one WC, one PC, and four lines with 2/1/1/0 VCs; each VC shall receive a unique serial (`VC-0001`, `VC-0002`, …) that is never reused after removal. The user shall be able to add/remove VCs and select any object to load its properties.

```
│ DEVICE TREE                                                             │
│  ▼ WC                            (mandatory)                           │
│   └─ PC-0001                     (1 by default, kMaxPc = 4)            │
│       ├─ Line 1 ─ VC-0001, VC-0002        (2 VCs)                      │
│       ├─ Line 2 ─ VC-0003                 (1 VC)                       │
│       ├─ Line 3 ─ VC-0004                 (1 VC)                       │
│       └─ Line 4                            (0 VCs)                     │
│   [+ Add VC]                                                           │
```

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26 · S28
- **Verify:** test_simui_topology · test_sim_vc_add_to_wc_zones
- **Task:** —
- **Evidence:** test_simui_topology · test_sim_vc_add_to_wc_zones
- **Deprecated by:** —

### SIM-F-004 — WC properties panel  [priority: M · status: implemented] {NEW}

The WC properties panel shall show the current irrigation status, date and time settings, irrigation schedule parameters, tank water/capacity, and peripheral fault flags (RS-485 communication channel, configuration flash, OLED, buzzer). The full WC functional specification governs the complete field list.

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26 · S18
- **Verify:** test_simui_topology
- **Task:** —
- **Evidence:** test_simui_topology
- **Deprecated by:** —

### SIM-F-005 — PC properties panel  [priority: M · status: implemented] {NEW}

The PC properties panel shall show the PC's current status, RS-485 address, pump on/off, and pressure setpoint, plus fault flags for leak, configuration-data storage, pump, valve, water meter, and RS-485 communication failure.

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26 · S18
- **Verify:** test_simui_topology
- **Task:** —
- **Evidence:** test_simui_topology
- **Deprecated by:** —

### SIM-F-006 — Line properties panel  [priority: M · status: planned] {CHANGED:2026-11-14}

The line properties panel shall distinguish commanded line-valve state, modeled physical state and hydraulic line-break injection. A break shall affect downstream modeled pressure/flow according to the declared hydraulic model. Pressure at a VC location shall be labelled model-only truth, not a VC sensor observation; controller diagnosis shall use only existing observable channels.

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S26 · F42
- **Verify:** test_simui_topology (legacy component reference); UI-S05 and SIM-A01 (provenance qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-007 — VC properties panel  [priority: M · status: planned] {CHANGED:2026-11-14}

The VC properties panel shall show controller-observed soil moisture, light, temperature and electrical status only where supported, with validity and freshness. Valve/sensor fault injections shall be distinct from controller diagnoses. Derived pressure and mechanical position, if shown, shall be labelled model-only truth. No VC pressure-sensor fault or pressure measurement shall be advertised as a production capability; exploratory virtual sensors shall be explicitly outside product qualification.

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S26 · S18
- **Verify:** test_simui_topology (legacy component reference); UI-S01 and SIM-A01 (provenance qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-008 — Toolbar and execution control  [priority: M · status: implemented] {NEW}

The toolbar shall control simulation execution with pause, step, reset and speed actions, a physical-simulation toggle, and topology save/load. `GET /api/v1/engine` shall report virtual time, pause state, generation and step count; `GET /api/v1/world` shall report tank volume, outflow, pulses and residual.

```
│ TOOLBAR: [⏸ pause] [⏭ step] [↺ reset] [speed ▾ x1/x2/x10] [phys ✓/✗] [save] [load] [▶ run scenario]
```

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26 · S18 · S32 · F25
- **Verify:** test_sim_speed
- **Task:** —
- **Evidence:** test_simui_api · test_sim_speed
- **Deprecated by:** —

### SIM-F-009 — Fault injection  [priority: M · status: implemented] {NEW}

The simulator UI shall inject faults two ways: per-object fault flags toggled directly in the properties panels (line break, valve/sensor/pump/RS-485 failures), and scoped injection via `POST /api/v1/faults` (electrical, hydraulic, communication, storage). Faults shall be applied as model inputs only — firmware diagnosis flags are never rewritten, so the controller observes the fault through its normal inputs.

- **Origin:** S18
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S18 · S08 · S39 · F42
- **Verify:** test_simui_api
- **Task:** —
- **Evidence:** test_simui_api · test_rs485_driver_faults
- **Deprecated by:** —

### SIM-F-010 — Physical/hydraulic simulation and pressure propagation  [priority: M · status: planned] {CHANGED:2026-11-14}

The simulator shall run the physical hydraulic environment by default and propagate pressure/flow through connected paths according to the declared pump, valve, line and fault model. Per-location pressure may be exposed as model truth, but a VC shall not report it as measured `pressure_pa` or `pressure_valid` because the fixed VC has no pressure sensor. Only supported PC pressure inputs may deliver pressure observations to production algorithms. Disabling physics shall identify resulting manual/frozen/unavailable inputs rather than fabricate healthy measurements.

- **Origin:** S08
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** S08 · S26
- **Verify:** test_physics · test_simui_topology (legacy component references); test_simui_wc_projection · test_sim_api (supported-host nested/flat VC pressure suppression and no VC pressure history; PC pressure retained); UI-S05/UI-S11 and SIM-A01 (full hardware-observability qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-011 — Topology persistence (fixture save/load)  [priority: M · status: implemented] {NEW}

The simulator shall persist the edited topology to a strict JSON fixture (`configs/simui_topology.json`) via `POST /api/v1/topology/save` and reload it via `POST /api/v1/topology/load`, with a full round-trip guarantee.

- **Origin:** S26
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S26
- **Verify:** test_simui_topology
- **Task:** —
- **Evidence:** test_simui_topology · configs/simui_topology.json
- **Deprecated by:** —

### SIM-F-012 — Test workbench with explicit authority and provenance  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall use the windows, controls and workflows specified in `test-ui.md` to edit physical fixture inputs, run scenarios and inspect outcomes. Each field shall identify world truth, injected input, controller-observed value or controller command. Product settings/actuation shall use product interfaces, not simulator property writes; measured values, decisions and diagnoses shall remain read-only. Unsupported hardware observations shall be labeled unavailable or model-only, never presented as installed sensors.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 items 2,4; input_documents/simui.md items 1-13; SIM-F-004..009; sim/test-ui.md
- **Verify:** Planned acceptance SIM-A01: browser walkthrough of every window/field in test-ui.md using WC, PC, line and VC selection; attempt read-only edits and verify product commands traverse the product path.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-013 — Reproducible runs, reset and artifacts  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall be able to pause, advance a declared virtual interval, resume, change pacing, and reset with an explicit retain-media or erase-media choice. Every run shall expose fixture/scenario/schema/model/controller versions, seed, initial civil time/time validity, timing profile, media identity and event order. Manual edits shall enter an exportable timed action log. Failure artifacts shall include initial inputs, assertions, observed/controller/world traces and final media references sufficient for headless replay.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 items 3-4; input_documents/sim.md §§8-9; SIM-T-003; sim/design-context.md
- **Verify:** Planned acceptance SIM-A02: replay a failing manual session headlessly at multiple pacing rates with identical ordered virtual observations; retaining media versus erasing it shall produce the documented distinct initial states.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-014 — Coverage-qualified automated campaign  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall be able to execute at least 50 distinct behavior-assessed file-driven scenarios sequentially without interaction, with external conditions, actions, expected outcomes and linked requirement IDs per scenario. The report shall distinguish passed, failed, unsupported, skipped and not-run cases and identify coverage by fixture and hazard. Renamed copies, parse-only cases and tests asserting only the injected flag shall not satisfy the minimum.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 item 3; input_documents/sim.md §9; SIM-T-004; sim/design-context.md coverage allocation
- **Verify:** Planned acceptance SIM-A03: clean isolated campaign with at least 50 distinct behavioral cases across the coverage allocation; introduce one false expectation and one unsupported capability and verify non-success exit/report without silently reducing the count.
- **Task:** GP-36
- **Evidence:** —
- **Deprecated by:** —

### SIM-F-015 — Explicit product-compatible and exploratory fixtures  [priority: M · status: planned] {NEW:2026-11-14}

Fixture selection shall include the source default (one WC, one PC, three pyramid lines and one trunk with two VCs), the test-UI demonstration (2/1/1/0 VCs), PC-only autonomous mode and the maximum supported 32-VC-plus-PC product configuration. The workbench shall identify unsupported/exploratory topology and sensor capabilities before running; it shall reject invalid product fixtures rather than silently truncate nodes. PC-only testing shall instantiate no active WC or VC controller, even if a workbench root remains visible.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §§1,3,8; input_documents/simui.md items 4,6; sim/world/rs485_network.cpp resync; sim/design-context.md S-01..03
- **Verify:** Planned acceptance SIM-A04: load all four fixtures, reject a 33rd product VC, show all 32 at maximum, distinguish the two defaults and run PC-only watering while proving no WC bus commands exist.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —
