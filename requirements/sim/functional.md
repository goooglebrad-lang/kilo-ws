# SIM — Functional Requirements (SIM-F-xxx)

Scope: user-visible simulation capabilities — the interactive simulator UI and the scenario/configuration runner.

### SIM-F-001 — Simulator web UI (testui)  [priority: M · status: implemented] {NEW}

The simulator shall expose a two-panel topology/properties web UI that supports topology edits, VC add/remove, per-object fault injection, pause/step/reset/speed control, and strict fixture save/load.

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
