# PC — Technical Requirements (PC-T-xxx)

Scope: pump-controller hydraulic sequencing, protection, metering, fencing and standalone runtime.

### PC-T-001 — Four-outlet pump/valve hydraulic sequence  [priority: M · status: planned] {NEW}

The PC shall implement the four-outlet pump/PWM contract and commissioned pressure/flow envelopes — prime, establish path, deliver, stop pump, observe coast, isolate, verify — reject doses below reliable meter/stop resolution, and avoid indefinite deadhead.

- **Origin:** GR-20
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-20 · F10 · F11
- **Verify:** GS-09/GS-22
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-T-002 — Dual-pressure cross-check  [priority: M · status: planned] {NEW}

The PC shall evaluate dual-pressure disagreement against the 5% of full-scale rule after range/reference verification with a commissioned persistence filter, apply ADC-reference/ground faults to all dependent analog channels, and not treat a shared sensor failure as two independent votes.

- **Origin:** GR-23
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-23
- **Verify:** GS-25
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-T-003 — Pump alternation + reserve attempt  [priority: M · status: planned] {NEW}

The PC shall alternate healthy pumps to balance measured runtime, persist starts/runtime/health, treat 30,000 hours as a maintenance/resource limit, and allow at most one bounded reserve attempt under D09 while preserving operation meters and budget.

- **Origin:** GR-24
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-24 · F28
- **Verify:** GS-26
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-T-004 — Protection lattice + dose metering  [priority: M · status: implemented] {NEW}

The PC shall enforce its protection lattice (wet, pressure disagreement, blockage, empty tank, leak, stuck valve, invalid sensor, pump exhausted, isolation unavailable) and meter dose from pulses while preserving terminal dose and a lifetime meter.

- **Origin:** S10
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S10
- **Verify:** test_pc
- **Task:** —
- **Evidence:** test_pc
- **Deprecated by:** —

### PC-T-005 — Operation fencing + idempotent replay  [priority: M · status: implemented] {NEW}

The PC shall fence START/RENEW/STOP by operation ID, replay an active operation idempotently, reject non-increasing IDs, and preserve the session high-water across reset.

- **Origin:** S10
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S10 · GP-14
- **Verify:** test_pc · test_pc_node
- **Task:** —
- **Evidence:** test_pc · test_pc_node
- **Deprecated by:** —

### PC-T-006 — Verified stop + post-stop flow lockout  [priority: M · status: implemented] {NEW}

The PC shall require valid no-flow telemetry before reporting a verified stop, shall lock out post-stop flow, and shall pre-reject infeasible doses.

- **Origin:** S10
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S10
- **Verify:** test_pc
- **Task:** —
- **Evidence:** test_pc
- **Deprecated by:** —

### PC-T-007 — TELEMETRY LEVEL reporting  [priority: M · status: implemented] {NEW}

The PC shall report tank level as level_ml with a validity flag in TELEMETRY so the CCU can present tank fullness.

- **Origin:** S39
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-25 · S39
- **Verify:** level round-trip tests
- **Task:** —
- **Evidence:** level round-trip tests
- **Deprecated by:** —

### PC-T-008 — PC-only runtime + authority handover  [priority: M · status: planned] {NEW}

The PC shall support a PC-only runtime with its own clock/config/budget/journal/scheduler/executor/history and diagnostics, plus a fenced authority handover to and from WC control.

- **Origin:** GP-33
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-33 · F06
- **Verify:** GS-01
- **Task:** GP-33
- **Evidence:** —
- **Deprecated by:** —
