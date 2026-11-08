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
