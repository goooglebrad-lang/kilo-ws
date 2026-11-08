# VC — Functional Requirements (VC-F-xxx)

Scope: user-visible valve-controller behavior — valve fault diagnostics.

### VC-F-001 — Valve diagnostics (SENSOR/COIL/STUCK)  [priority: M · status: implemented] {NEW}

The VC shall diagnose valve faults as STUCK, COIL or SENSOR by comparing commanded and sensed position with supply and soil measurements, report ambiguous faults as ambiguous, and never fabricate a PASS for unsupported checks.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S11 · D07
- **Verify:** test_vc
- **Task:** —
- **Evidence:** test_vc
- **Deprecated by:** —
