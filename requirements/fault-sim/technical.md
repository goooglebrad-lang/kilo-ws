# FLT — Technical Requirements (FLT-T-xxx)

Scoped, boundary-accurate fault injection in the simulation world, driver layer and storage media.

### FLT-T-001 — Boundary-accurate fault injection  [priority: M · status: planned] {NEW}

Faults shall act at their actual physical boundary — power rail, mechanical actuator, sensor signal, wire byte/timing and media write/erase — and shall include partial, intermittent, delayed and common-cause faults plus device-specific reboot; unsupported injection shall be rejected rather than reported as a successful cosmetic flag.

- **Origin:** GR-45
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GR-45 · F42
- **Verify:** GS-44
- **Task:** GP-24
- **Evidence:** —
- **Deprecated by:** —

### FLT-T-002 — Scoped FaultInjector + media faults  [priority: M · status: implemented] {NEW}

Fault injection shall be scoped (electrical, hydraulic, communication, storage) and applied only as model inputs, never by rewriting firmware diagnosis flags, and media faults shall cover whole-operation failure, torn write after N bytes, one-shot sync failure and backend false-ack rejection.

- **Origin:** S08
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S08 · S07
- **Verify:** S08 fault-injection tests · S07 tear matrix 0/4/8/12/16/18
- **Task:** —
- **Evidence:** S08 fault-injection tests · S07 tear matrix 0/4/8/12/16/18
- **Deprecated by:** —

### FLT-T-003 — Driver-level faults (overrun/DE/ADC latency)  [priority: M · status: implemented] {NEW}

The simulated driver path shall inject RS-485 receive overrun, DE-turnaround and ADC sampling-latency faults so driver-level timing defects are exercised through the real receive, transmit and analog paths.

- **Origin:** S39
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** Task-8 · S39
- **Verify:** test_rs485_driver_faults
- **Task:** —
- **Evidence:** test_rs485_driver_faults
- **Deprecated by:** —

### FLT-T-004 — Fault matrix + inhibition scope  [priority: M · status: blocked] {NEW}

A fault switch shall exercise the real detection path rather than merely reporting a fault, and fault inhibition shall cover the entire shared hydraulic hazard, including a Trunk/PC-wide dependency scope with a reconcile/clear path exposed through the API.

- **Origin:** F42
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** F42 · F43
- **Verify:** GS-23/GS-24
- **Task:** GP-24/GP-21
- **Evidence:** —
- **Deprecated by:** —

### FLT-T-005 — Capability matrix and isolated deterministic composition  [priority: M · status: planned] {NEW:2026-11-14}

Each injection shall declare hardware boundary, supported target/capability, parameters, symptom path, expected detection/inhibition, removal semantics and realism limitations. Injection state shall be scoped to run/generation/device/media and shall not leak into parallel or later tests. Overlapping faults shall have a documented deterministic composition order or be rejected. Device reboot shall reset only the selected controller and volatile peripheral state while preserving declared durable media and unaffected devices.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §8 items 3-5; input_documents/sim.md §5; FLT-T-001; fault-sim/design-context.md
- **Verify:** Planned acceptance FLT-A03: concurrent runs with equal IDs, repeated seeded intermittent faults, overlapping overrides, reset with pending injection and isolated PC/VC reboot; compare canonical symptoms and prove no cross-run or unintended all-node reset.
- **Task:** GP-24
- **Evidence:** —
- **Deprecated by:** —

### FLT-T-006 — Boundary-to-reaction causal evidence  [priority: M · status: planned] {NEW:2026-11-14}

Fault tests shall record injection, affected adapter inputs, controller observations, decisions and physical outputs in causal order. Assertions shall observe independent safe outputs and bounded reaction using the accepted timing profile. The harness shall not modify controller diagnosis, operation state or safety permission to force the expected outcome, and inability to detect a fault with installed sensors shall be reported as a diagnosability limit, not fixed by invented telemetry.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §§5,8; input_documents/sim.md §5; FLT-T-002; SIM-T-012; fault-sim/design-context.md
- **Verify:** Planned acceptance FLT-A04: bypass a detector intentionally and verify the behavioral oracle fails although injection state is effective; unsupported VC pressure fault shall not become hardware-qualified evidence.
- **Task:** GP-24
- **Evidence:** —
- **Deprecated by:** —
