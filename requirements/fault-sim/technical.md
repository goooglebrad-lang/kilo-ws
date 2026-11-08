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
