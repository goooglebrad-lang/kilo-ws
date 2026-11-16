# FLT — Functional Requirements (FLT-F-xxx)

Scope: operator-visible fault experiments and their relationship to real controller diagnosis.

### FLT-F-001 — Inspectable fault experiment lifecycle  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall select a supported device/boundary, fault mode, effective virtual time, duration and bounded parameters; preview affected scope; and inspect scheduled/effective/removed/rejected/unsupported state independently from controller diagnosis. Active injections shall be enumerated with stable IDs and included in reproducible artifacts. Unsupported injections shall fail visibly without changing live state.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 items 3-4; input_documents/sim.md §5; input_documents/simui.md items 3,8-13; sim/test-ui.md Fault Composer
- **Verify:** Planned acceptance FLT-A01: schedule, apply, inspect and remove one supported fault per boundary family; submit unsupported target/mode and verify refusal, unchanged inputs and truthful timeline state.
- **Task:** GP-24
- **Evidence:** —
- **Deprecated by:** —

### FLT-F-002 — Recovery experiment without implicit re-arm  [priority: M · status: planned] {NEW:2026-11-14}

The tester shall see the physical fault, sensed symptoms, controller diagnosis, inhibited hydraulic scope and recovery eligibility separately. Clearing an injection shall not acknowledge firmware faults, restore permission, fabricate healthy feedback or restart an interrupted watering operation. A combined-fault experiment shall expose common dependencies and report unsupported combinations instead of silently dropping faults.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §5; FLT-T-001; FLT-T-004; sim/test-ui.md UI-S05..06
- **Verify:** Planned acceptance FLT-A02: inject common rail/bus failure plus stuck valve, remove only one input and verify remaining hazard/inhibition; remove all and verify separate product recovery/re-arm and no resumed dose.
- **Task:** GP-24
- **Evidence:** —
- **Deprecated by:** —
