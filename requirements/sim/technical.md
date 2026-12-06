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

### SIM-T-010 — Closed-loop controller/world separation  [priority: M · status: planned] {NEW:2026-11-14}

The simulator shall compose real WC CCU, WC PSU, PC and VC application cores with explicit clock, serial, GPIO/ADC/pulse and media adapters. Controller outputs shall drive the world; hardware-observable adapters shall feed controller inputs; a separate observer shall inspect truth for assertions. Test UI, HTTP projection and scenario assertions shall not directly set controller faults, successful completion or actuator feedback. Shortcuts/mocks shall be declared in the run manifest and shall not qualify as full closed-loop evidence.

The headless direct-core WC link adapter shall mask both downlink commands and
uplink ACK/feedback per device, without pausing local cores or lease/permit time.
It shall expose reached-core START/STOP/OPEN/RENEW counts, actual dropped-command
counts, feedback availability and VC lease expiry for non-vacuous active-loss
assertions. A coordinator that emits no downlink command may have zero drops.
This adapter shall not be represented as wire-timing or physical-closure evidence.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** 2026-12-03
- **Trace:** input_documents/system.md §8 items 1,5-9; input_documents/sim.md §§1,5-7; SIM-T-001; SIM-T-008; plans/host-ccu-harness-plan.md; sim/design-context.md decomposition
- **Verify:** test_scenario (active-VC loss, PC loss and link/counter reset); SC074 (1,000,000 uL request active by 900 ms, VC loss at 1 s/reconnect at 14 s after local lease expiry, one START/OPEN and no restart). Planned full acceptance SIM-A05: trace browser/manual/scheduled/moisture commands through shared controller, wire, actuator and sensor paths; disconnect each adapter and verify natural failure instead of projection-created success.
- **Task:** GP-19 / GP-23
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-011 — Deterministic scheduling and mutation boundary  [priority: M · status: planned] {NEW:2026-11-14}

One virtual-time owner shall totally order external actions, wire delivery, controller service, world integration, sensor sampling and observations using a documented stable tie-break rule. Step size, integration tolerances and zero-time event limits shall be explicit bounded parameters. Paused reads shall not advance time; simultaneous browser writes shall be serialized with generation/revision checks. Reset shall invalidate queued old-generation actions. Speed shall change pacing only; civil-time jumps shall not move monotonic deadlines.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/sim.md §8; SIM-T-003; SIM-T-005; plans/host-ccu-harness-plan.md phases 3,5
- **Verify:** Planned acceptance SIM-A06: same seed/input at x1/x2/x10 and with different polling clients yields identical canonical virtual trace; test same-instant stop/renewal, civil clock jump, reset with pending action and stale browser mutation.
- **Task:** GP-23
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-012 — Hardware-observability and fidelity contract  [priority: M · status: planned] {NEW:2026-11-14}

Each modeled sensor, actuator, rail and medium shall declare its fixed-hardware counterpart, units, quality, delay, range, simplifications and qualification level. Model-only quantities such as per-VC hydraulic pressure shall not enter target-equivalent telemetry without a supported sensor. World models shall account for tank/pipe/outlet/soil volume and loss with declared conservation tolerance. Virtual bus contention and delays shall not be serialized away. Host evidence shall explicitly exclude electrical, RF, real-time scheduling, calibration, filesystem power-loss and mechanical guarantees not independently measured.

The supported host adapter shall suppress VC pressure validity and sensor-fault
claims in both nested and flattened product snapshots, and omit VC pressure from
product sensor history while retaining supported PC pressure observations. Test-UI
VC pressure, validity and pressure-fault fields shall be labeled model-only.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** 2026-12-03
- **Trace:** input_documents/system.md §8 items 1,5; input_documents/simui.md items 7,12-13; input_documents/vc.md hardware; input_documents/pc.md hardware; docs/SYSTEM-DESIGN.md §1.6; sim/design-context.md S-03
- **Verify:** test_simui_wc_projection · test_sim_api (bounded supported-host pressure separation); planned acceptance SIM-A07: full adapter inventory review, conservation residual over repeat cycles, sensor lag/invalidity and simultaneous replies; report the hardware evidence still required for every unqualified limit.
- **Task:** GP-22
- **Evidence:** —
- **Deprecated by:** —

### SIM-T-013 — CI campaign isolation and independent oracles  [priority: M · status: planned] {NEW:2026-11-14}

CI shall run strict schema/unit/component/scenario tests and the test-UI browser acceptance separately from target build/size and hardware gates. Every scenario shall use a private media/action namespace, bounded virtual execution and bounded wall watchdog, with cleanup and retained failure artifacts. Oracles shall independently check physical output, allowed state transitions, timing and negative actuation, rather than echoing control flags. Missing tools, unsupported features, hangs, assertion failures and insufficient qualified scenario count shall not be reported as pass.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 item 3; SIM-T-004; docs/TESTING.md; .github/workflows/ci.yml; sim/design-context.md CI acceptance
- **Verify:** Planned acceptance SIM-A08: clean host-only build/campaign, two concurrent isolated runs, deliberate assertion failure, hang, stale-media contamination and missing-browser dependency; verify bounded non-success plus replay artifacts, with no claim that host pass proves target operation.
- **Task:** GP-36
- **Evidence:** —
- **Deprecated by:** —
