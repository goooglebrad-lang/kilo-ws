# SYS — Functional Requirements (SYS-F-xxx)

System-wide functional behavior: operation control semantics, local autonomy, self-test, shutdown and backup/reset.

### SYS-F-001 — STOP and ABORT_ALL semantics  [priority: M · status: planned] {NEW}

The system shall define STOP(operation_id) as terminating that active or queued operation and cancelling its remaining subdoses with no automatic resume, and define ABORT_ALL as safely stopping all owned deliveries, clearing queues, and latching automatic-run suspension until an explicit re-enable; a wrong-target STOP shall not affect another run.

- **Origin:** GR-05
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-05
- **Verify:** GS-07
- **Task:** GP-18
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-002 — Local autonomy and clock quality  [priority: M · status: planned] {NEW}

Local watering and protection shall remain independent of WiFi, browsers, weather services, and notifications, and the system shall expose clock holdover quality, last sync, reset reason, and restart count; invalid civil time shall inhibit schedules but shall not inhibit emergency STOP.

- **Origin:** GR-16
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-16
- **Verify:** GS-16
- **Task:** GP-06/GP-34
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-003 — Self-test modes and terminal results  [priority: M · status: planned] {NEW}

Self-tests shall support minimal, medium, and maximum modes and terminate with PASS/FAIL/UNSUPPORTED/SKIPPED/INCOMPLETE plus evidence per check; hydraulic tests shall require explicit authorization and available water, obey caps, never run automatically on boot, and preserve incomplete status across a boot or restart.

- **Origin:** GR-29
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-29
- **Verify:** GS-30
- **Task:** GP-30
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-004 — Safe power-off handshake  [priority: M · status: planned] {NEW}

Safe power-off shall be a handshake that stops and isolates, determines residual-flow confidence, commits required state, and acknowledges readiness before applicable power is removed; when isolation or persistence is uncertain the system shall show not-ready/unsafe with the required manual action, and emergency stop shall never wait for storage.

- **Origin:** GR-30
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-30
- **Verify:** GS-31
- **Task:** GP-31
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-005 — Backup, import and factory reset  [priority: S · status: planned] {NEW}

The system shall export and import validated configuration backups separately from logs and WiFi secrets, and factory reset shall disarm, distinguish network-only reset from irrigation reset, and not silently erase lifetime safety or service counters; imported mappings shall require validation and re-arm.

- **Origin:** GR-41
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-41
- **Verify:** GS-41
- **Task:** GP-39
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-006 - Supported installations and commissioning  [priority: M · status: planned] {NEW:2026-11-14}

The system shall support the default installation (one WC, one PC, two VCs, three pyramid networks, one trunk, one tank) and the commissioned PC-only installation (four pyramid outputs, no WC or VCs). It shall support up to 32 VCs on the existing bus without requiring additional hardware. First use, replacement, topology edits and restored configuration shall remain disarmed until identity, hydraulic mappings, calibration, safety limits and authority are validated. Discovery shall not itself authorize watering.

- **Origin:** input_documents/system.md sections 1-4
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-SYS; SYS-T-001; SYS-T-008
- **Verify:** system/acceptance.md SA-01, SA-02, SA-03 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-007 - User-owned topology and watering intent  [priority: M · status: planned] {NEW:2026-11-14}

The operator shall be able to name and configure networks, associate existing PC outputs and VC identities, replace VCs, and define plant groups through the product UI. A pyramid shall expose group size and equal-division assumptions; a trunk shall expose its individual VC destinations. The system shall reject conflicting physical-path assignments and unsupported sensor bindings. A user shall be able to configure scheduled portion watering or soil-moisture maintenance, inspect the resulting targets and eligibility, and see why a target is inhibited. Ambient humidity shall not substitute for soil moisture.

- **Origin:** input_documents/system.md sections 2, 4, 6; input_documents/webui2.md section 4.3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-SYS; SRC-UI; WC-F-001; WC-F-002; SYS-T-002
- **Verify:** system/acceptance.md SA-03, SA-04 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-008 - Explained readiness and intervention  [priority: M · status: planned] {NEW:2026-11-14}

For each target and requested action, the system shall expose ready, inhibited, unsupported or unknown status with the responsible condition, last observation and corrective action. The operator shall be able to inspect active and queued operations, stop a selected operation, invoke ABORT_ALL, inspect faults and explicitly re-arm after prerequisites are restored. Acknowledgement, fault clearance and re-arm shall be distinct actions. Browser disconnection shall not disable local protection or imply that an operation stopped.

- **Origin:** input_documents/system.md sections 4-7; derived safety clarification
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-SYS; SYS-F-001; SYS-F-002; SYS-T-007
- **Verify:** system/acceptance.md SA-05, SA-06 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-009 - Maintenance and water-accounting workflow  [priority: M · status: planned] {NEW:2026-11-14}

The operator shall be able to record a physical tank refill, prime water paths, and blow out paths as separate operations. Each hydraulic maintenance action shall state the required physical preparation, selected paths, bounded execution limits and stop controls before starting. Maintenance consumption, uncertain consumption and watering consumption shall be separately reported; recording a refill shall neither energize a pump nor claim that an automatic refill mechanism exists. Unsupported sensing shall not be displayed as a measured quantity.

- **Origin:** input_documents/pc.md sections 3, 6; input_documents/webui2.md section 4.6
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-PC; SRC-UI; PC-F-001; SYS-T-010
- **Verify:** system/acceptance.md SA-07 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-010 - End-to-end development and simulation use  [priority: M · status: planned] {NEW:2026-11-14}

The developer/operator shall be able to run the controller algorithms on a host, configure the simulated installation, manipulate environmental conditions and faults through a separate test UI, and execute at least 50 automated scenarios with explicit expected outcomes. Product controls shall traverse production control interfaces rather than directly changing simulated physical truth. Results shall identify simulated, hardware-qualified and unsupported behavior separately; a passing simulation shall not constitute hardware qualification.

- **Origin:** input_documents/system.md section 8; input_documents/sim.md; input_documents/simui.md
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-SIM; SRC-SIMUI; SYS-T-014
- **Verify:** system/acceptance.md SA-12 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —

### SYS-F-011 - Inspectable lifecycle and service information  [priority: M · status: planned] {NEW:2026-11-14}

The operator shall be able to inspect controller identity, firmware and compatibility, calibration provenance, actuator service counters, diagnostic results and watering history; export configuration and history; and initiate supported software updates without altering hardware. Replacement shall preserve historical identity and lifetime attribution, while reporting which new-device settings require recommissioning. Unsupported update or recovery capabilities shall have an explicit explanation rather than an apparently successful control.

- **Origin:** input_documents/system.md sections 7-8; input_documents/wc.md section 3; input_documents/pc.md section 6
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** SRC-SYS; SRC-WC; SRC-PC; SYS-F-005; SYS-T-012
- **Verify:** system/acceptance.md SA-08, SA-09 (specified, not executed)
- **Task:** requirements-to-architecture
- **Evidence:** —
- **Deprecated by:** —
