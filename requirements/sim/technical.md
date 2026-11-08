# SIM — Technical Requirements (SIM-T-xxx)

Scope: simulation architecture — shared host/target orchestration, the authoritative world model, deterministic control, traceability, and the host CCU harness.

### SIM-T-001 — Shared orchestration target/host  [priority: M · status: planned] {NEW}

The target and host shall share the same application orchestration and safety, command, and persistence contracts, substituting peripherals through explicit adapters; the product API shall read snapshots and submit commands rather than manipulating simulator truth or a parallel actuator model.

- **Origin:** GR-42
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-42 · F23
- **Verify:** GS-42
- **Task:** GP-19 / GP-23
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-002 — Authoritative simulation world  [priority: M · status: planned] {NEW}

The simulator shall provide one authoritative world connecting tank, pump, common meter, line storage/leak/resistance, outlets, VCs, and per-zone soil, where actuator outputs drive world dynamics and sensor adapters expose only hardware-observable measurements and delays, including sufficient infiltration/drying and sensor lag for moisture-policy tests.

- **Origin:** GR-43
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-43 · F41
- **Verify:** GS-42
- **Task:** GP-22
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-003 — Deterministic simulation control  [priority: M · status: planned] {NEW}

Deterministic simulation shall have explicit initial civil time, monotonic clock, seed/config/version, ordered events, and reset semantics; speed shall scale wall-clock pacing only, never physics or pulse count per simulated second, and HTTP/storage/notification traffic shall not drive time.

- **Origin:** GR-44
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-44 · F13 · F25
- **Verify:** GS-43
- **Task:** GP-23
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-004 — Requirement traceability + scenario coverage  [priority: M · status: planned] {NEW}

Each original and adopted requirement shall be traced to unit/component/system/browser/hardware evidence, with at least 50 behavior-assessed scenarios using default, PC-only, and 32-VC-plus-PC fixtures and exercising repeat cycles, numerical boundaries, and negative actuation assertions with independent oracles.

- **Origin:** GR-46
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-46 · F24
- **Verify:** GS-45
- **Task:** GP-36
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-005 — Deterministic event engine  [priority: M · status: implemented] {NEW}

The simulation core shall provide a virtual monotonic clock and a deterministic total-ordered event queue with generation-tagged handles, bounded trace, zero-time budget, and pause/resume.

- **Origin:** S03
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S03
- **Verify:** test_engine
- **Task:** —
- **Evidence:** test_engine
- **Deprecated by:** —

### SIM-T-006 — World models + conservation  [priority: M · status: implemented] {NEW}

The simulator shall model tank, pipe, pump, valve, flow meter, and soil as a closed hydraulic system that conserves mass and exposes only sensor-observable measurements.

- **Origin:** S08
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S08
- **Verify:** test_physics
- **Task:** —
- **Evidence:** test_physics (mass-balance residual 0)
- **Deprecated by:** —

### SIM-T-007 — Rs485Network node models  [priority: M · status: implemented] {NEW}

The RS-485 simulation shall place one real VC/PC node instance per address on a single virtual bus and support HELLO discovery, OPEN/CLOSE, PC start/stop/renew, TELEMETRY reads, and driver fault injection.

- **Origin:** S29
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S29
- **Verify:** test_rs485_network
- **Task:** —
- **Evidence:** test_rs485_network
- **Deprecated by:** —

### SIM-T-008 — sim↔WC bridge + projection  [priority: M · status: implemented] {NEW}

The bridge shall expose simulator world state to the WC model through a source seam and project the WC view and topology, keeping WC confined to defined read accessors and commands.

- **Origin:** S27
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S27 · S28
- **Verify:** test_simui_wc_projection · test_wc_sim_bridge
- **Task:** —
- **Evidence:** test_simui_wc_projection · test_wc_sim_bridge
- **Deprecated by:** —

### SIM-T-009 — Host CCU harness + file media  [priority: M · status: implemented] {NEW}

The host CCU harness shall substitute hardware through the HAL clock seam and file-backed media, and shall support selectable simulation speed presets.

- **Origin:** S32
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S32
- **Verify:** test_file_media · test_sim_speed
- **Task:** —
- **Evidence:** test_file_media · test_sim_speed
- **Deprecated by:** —
