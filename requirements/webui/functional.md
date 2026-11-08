# UI — Functional Requirements (UI-F-xxx)

Scope: user-visible behavior of the local web UI (zone-centric views, live operation state, notifications/localization, product sections).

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
