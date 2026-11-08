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
