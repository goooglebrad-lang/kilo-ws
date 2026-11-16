# PC — Functional Requirements (PC-F-xxx)

Scope: user-visible pump-controller behavior — maintenance operations, standalone watering and power-off readiness.

### PC-F-001 — Prime/load + blow-out operations  [priority: M · status: planned] {NEW}

Prime/load and blow-out shall be exclusive, bounded and interruptible operations using the same owner as watering, requiring operator acknowledgement of inlet/filter setup and keeping air runtime separate from delivered irrigation volume.

- **Origin:** GR-28
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-28 · F36
- **Verify:** GS-29
- **Task:** GP-30
- **Evidence:** —
- **Deprecated by:** —

### PC-F-002 — Standalone program + authority  [priority: M · status: implemented] {NEW}

The PC shall load, read back and enable a standalone program and shall fence WC-controlled versus standalone authority so exactly one owner actuates.

- **Origin:** S13
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S13 · D01
- **Verify:** SC16-SC22
- **Task:** —
- **Evidence:** SC16-SC22
- **Deprecated by:** —

### PC-F-003 — Maintenance counters + power-off readiness  [priority: M · status: implemented] {NEW}

The PC shall maintain maintenance/service counters and report power-off readiness from stop/isolate/residual-flow evidence, keeping an acknowledged fault distinct from a cleared condition.

- **Origin:** S14
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S14
- **Verify:** fault-ack SC69
- **Task:** —
- **Evidence:** fault-ack SC69
- **Deprecated by:** —

## Source Expansion (2026-11-14)

Source obligations are distinguished from proposed refinements in Origin/Trace.
All additions are planned; refined policies remain unapproved until resolved in
[design-context.md](design-context.md) and [the decision register](../DECISIONS.md).

### PC-F-004 — Explicit modes and boot authority  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall expose TEST, AUTO and SLAVE modes and a separate effective actuator-authority/readiness state. AUTO shall execute only a valid enabled standalone four-Pyramid program without VCs; SLAVE shall execute WC commands while retaining local protections. TEST shall identify every suppressed diagnostic and any direct-output command. The source AUTO-on-power-up rule conflicts with the later persisted-authority model; until resolved, neither a mode label nor a bus connection shall be represented as permission to water.

- **Origin:** input_documents/pc.md §4; source contradiction
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-F-002 · PC-T-008 · input_documents/system.md §§3,6 · design-context.md PC-C01
- **Verify:** Planned mode/authority matrix: blank/corrupt/valid program, WC-controlled reset, diagnostic host attached and mode switch while active; exactly one owner, no unintended actuation.
- **Task:** GP-01/GP-33
- **Evidence:** —
- **Deprecated by:** —

### PC-F-005 — Metered outlet operation and outcome  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall select a configured outlet among LINE1-LINE4 and report operation identity, selected pump/outlet, requested amount, common-meter measured amount and quality, elapsed time, pressure/flow and terminal reason. It shall distinguish complete, stopped, rejected, failed and uncertain outcomes. Metered inlet volume shall not be described as measured per-plant delivery, and equal Pyramid splitting shall be a commissioned installation assumption.

- **Origin:** input_documents/pc.md §§2-3; input_documents/system.md §2
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-001 · PC-T-004 · WC-F-001
- **Verify:** Planned acceptance: each outlet, partial stop, meter loss and reserve changeover; no requested volume substituted for missing measurements.
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-F-006 — Degraded pump service and resource reporting  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall report each pump's health, activation count, accumulated energized runtime and remaining resource relative to the source 30,000-hour limit. A justified reserve switch shall be visible with its cause and preserved partial-volume record; one healthy pump shall be distinguishable from total pump failure. A pressure/flow symptom shall be reported as a suspected cause until diagnostic evidence supports a pump-specific failure.

- **Origin:** input_documents/pc.md §§2-3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-003 · input_documents/pc.md:29,49-51 · design-context.md PC-P02
- **Verify:** Planned acceptance: alternating healthy pumps, one failed, both failed, low-flow caused by empty tank and resource boundary; no destructive retry on a shared hazard.
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-F-007 — Maintenance progress and setup confirmation  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall expose prime/load and blow-out progress by outlet, pump, elapsed duration, pressure and meter quality, and shall accept interruption through RS-485. Load shall require confirmation that the inlet/filter is in water; blow-out shall require confirmation that it is removed/disconnected as described by the source. The controller shall not claim to sense that manual setup. Completion criteria and maximum duration shall be commissioned separately for air and water, and an air-mode Hall reading shall not be credited as delivered water without validated calibration.

- **Origin:** input_documents/pc.md §3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-F-001 · WC-F-006 · CP-03/CP-04/CP-06
- **Verify:** Planned acceptance: all four outlets sequenced, operator stop in each stage, incorrect setup symptom, missing telemetry and maximum timeout produce explicit terminal outcomes.
- **Task:** GP-30
- **Evidence:** —
- **Deprecated by:** —

### PC-F-008 — Service diagnostics and persisted data access  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall permit bounded RS-485 readback of configuration/calibration, supply/current/wet/reference/ground diagnostics, available pressure/flow/level/environment samples, mechanical counters, current faults and chronological historical faults/events in AUTO and SLAVE. Service writes and counter resets shall identify affected data and report acceptance/effective revision; unavailable measurements shall be explicit. Acknowledgement shall not erase an active fault or historical record.

- **Origin:** input_documents/pc.md §§1,4,6
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-F-003 · PC-T-004 · input_documents/pc.md:95-108
- **Verify:** Planned read/write/readback tests in both modes; invalid limits rejected; active fault survives acknowledgement and selective service-counter reset.
- **Task:** GP-20/GP-33
- **Evidence:** —
- **Deprecated by:** —

### PC-F-009 — Local indication contract  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall indicate ready, waiting, unable-to-water fault, watering, software failure, power-off-ready and power-absent states on its existing green/red LEDs according to source §5. Nonfatal error indication shall remain distinct from a fatal fault. Startup shall turn both LEDs on for two seconds and fade them out over two seconds once per boot. SLAVE waiting shall indicate absent control communication; AUTO waiting shall indicate absent valid configuration.

- **Origin:** input_documents/pc.md §5
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/pc.md:69-93 · design-context.md PC-A03
- **Verify:** Planned waveform/state-table tests including 200/500 ms sharp, 100/1000 ms short, 100/100 ms frequent and one-second soft cycles; timing tolerance remains a target measurement parameter.
- **Task:** GP-20/GP-34
- **Evidence:** —
- **Deprecated by:** —
