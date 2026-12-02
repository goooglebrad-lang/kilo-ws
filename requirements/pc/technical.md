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

Delivery intent shall be positive known volume. Saturated/unknown dose conversion or pulse-accumulator precision loss shall not be valid finite evidence or trustworthy completion, and active loss shall stop through the protection path.

- **Origin:** S10
- **Added:** 2026-11-07 · **Changed:** 2026-11-23
- **Trace:** S10
- **Verify:** test_pc · test_pc_node
- **Task:** —
- **Evidence:** test_pc · test_pc_node
- **Deprecated by:** —

### PC-T-005 — Operation fencing + idempotent replay  [priority: M · status: implemented] {NEW}

The PC shall fence START/RENEW/STOP by operation ID, replay an active operation idempotently, reject non-increasing IDs, and preserve the session high-water across reset.

Portable accepted-command replay shall retain a bounded volatile history keyed by
command/operation/source/session and renewal sequence as applicable. Exact retained
intent shall report historical acceptance without mutating outputs, metering,
permits or newer work; changed intent shall conflict. Eviction shall preserve core
fences, ordinary local/fault re-arm shall retain history, and STOP_ALL shall never
be suppressed. New-boot initialization clears this RAM history; authenticated,
reboot-persistent authority remains a separate GP-14 qualification gate.

- **Origin:** S10
- **Added:** 2026-11-07 · **Changed:** 2026-12-01
- **Trace:** S10 · GP-14
- **Verify:** test_pc · test_pc_node · test_node_runtime (volatile acceptance/cache and real-wire scope; reboot authority remains gated)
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

## Source Expansion (2026-11-14)

Source obligations are distinguished from proposed refinements in Origin/Trace.
All additions are planned; policy refinements and engineering values require the
approval/evidence recorded in [design-context.md](design-context.md).

### PC-T-009 — Single actuator owner and output map  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall arbitrate standalone, WC, maintenance, hydraulic-test and TEST requests through one output owner with protection/STOP priority. It shall map the six existing M1-M6 outputs to exactly two pumps and four normally closed valves only after pin/mapping verification. Different operations shall not overlap on the common inlet meter/manifold; conflicting requests shall receive explicit rejection or documented upstream queueing. Direct TEST control shall not bypass the owner.

- **Origin:** input_documents/pc.md §§2,4,7; proposed ownership refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-001 · PC-T-008 · CP-01 · design-context.md PC-C03
- **Verify:** Planned concurrent-command tests for every request class, STOP/protection at each transition and invalid output maps; at most one admitted hydraulic operation.
- **Task:** GP-18/GP-20/GP-33
- **Evidence:** —
- **Deprecated by:** —

### PC-T-010 — Local pressure regulation bounds  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall regulate manifold pressure locally using the active pump's PWM and a commissioned control profile specifying setpoint, sample/control cadence, minimum/maximum drive, startup ramp, saturation behavior, settling window and hard pressure limits. It shall qualify sensor range/freshness before regulation and distinguish failure to establish pressure, excessive pressure and regulation saturation. Pressure disagreement shall be evaluated as greater than 5% of verified full-scale range, not 5% of the current reading; a single accessible pressure channel shall not masquerade as dual redundancy.

- **Origin:** input_documents/pc.md §§2-3; proposed control-profile refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-001 · PC-T-002 · CP-04/CP-10/CP-11 · design-context.md PC-C02
- **Verify:** Planned boundary tests at 5% and above, PWM saturation, sensor latency/staleness and blocked path; stability/overshoot acceptance requires approved bench-derived CP-04 bounds.
- **Task:** GP-20
- **Evidence:** —
- **Deprecated by:** —

### PC-T-011 — Hall acquisition and metering uncertainty  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall acquire Hall pulse count and pulse timing without loss within a verified maximum frequency, atomically snapshot ISR counters and derive flow/volume using a versioned calibration. It shall define rejection/debounce rules, counter rollover handling, sample interval and no-pulse timeout; no pulses shall be distinguished from unavailable acquisition. Volume accounting shall include startup/coast pulses and partial reserve attempts exactly once. The minimum supported dose shall follow pulse quantization, stopping latency and hydraulic uncertainty rather than an arbitrary UI minimum.

- **Origin:** input_documents/pc.md §3; proposed acquisition refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-004 · PC-T-006 · CP-03/CP-05/CP-06
- **Verify:** Planned pulse-train tests at zero, minimum, maximum, bounce and counter wrap; gravimetric dose error <= approved CP-03 envelope, including stop overshoot.
- **Task:** GP-20/GP-34
- **Evidence:** —
- **Deprecated by:** —

### PC-T-012 — Diagnostic evidence and shared ADC failure  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall evaluate reference and ground mean/range/spread checks, supply/current, enclosure wetness, available actuator test points and sensor plausibility with calibrated limits and freshness. A failed reference/ground check shall invalidate dependent analog conclusions. Aggregate current and M1-M6 voltage test points shall not be treated as direct per-actuator current or mechanical position. Leak, blockage, empty inlet and pump degradation shall be hypotheses differentiated by commissioned pressure/flow/level/electrical evidence, with an ambiguous/unavailable outcome where discrimination is impossible.

- **Origin:** input_documents/pc.md §§1,3,7; diagnostic refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-002 · PC-T-004 · CP-10/CP-11
- **Verify:** Planned fault matrix: common reference error, wet sensor trip, frozen pressure, absent flow, empty tank and blocked valve; no simulator fault label enters controller diagnosis.
- **Task:** GP-20/GP-21/GP-34
- **Evidence:** —
- **Deprecated by:** —

### PC-T-013 — FRAM record classes and interruption recovery  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall partition its fixed 1-Mbit I2C FRAM for versioned settings/calibrations/limits, authority/program state, active-pump state, per-pump/per-valve starts/runtime, diagnostic counters, active/historical faults and chronological operation events. Encodings shall define units, widths, overflow behavior, generation/integrity and atomic recovery. Ring eviction shall preserve required authority/fences, unresolved operations and lifetime counters. Storage failure shall block unsafe new admission without delaying STOP; corrupt records shall not produce a valid enabled program or zeroed lifetime history presented as genuine.

- **Origin:** input_documents/pc.md §§1,6; persistence refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-003 · PC-T-005 · PC-T-008 · CP-16 · docs/STORAGE.md
- **Verify:** Planned capacity ledger for 128 KiB and power cuts at each record boundary; readback retains prior committed settings and conservative active-operation accounting.
- **Task:** GP-09/GP-10/GP-33
- **Evidence:** —
- **Deprecated by:** —

### PC-T-014 — Standalone clock and communications coexistence  [priority: M · status: planned] {NEW:2026-11-14}

The standalone PC shall qualify RTC/calendar validity after boot and synchronization, execute only commissioned schedules with valid time, and use monotonic deadlines for duration, protection and permits. An attached diagnostic host shall use the same RS-485 functions without implicitly seizing hydraulic authority or enabling a program. Time edits, power loss and communication reconnect shall not replay an already claimed occurrence; actual RTC retention and holdover shall be established from existing hardware, not assumed from the crystal alone.

- **Origin:** input_documents/pc.md §§3-4; input_documents/system.md §3; proposed clock refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-008 · SYS-F-002 · CP-15 · design-context.md PC-C01
- **Verify:** Planned standalone tests: invalid RTC, backward/forward time jump, diagnostic attach, reset in delivery and missed occurrence; no duplicate or uncontrolled catch-up.
- **Task:** GP-06/GP-33
- **Evidence:** —
- **Deprecated by:** —

### PC-T-015 — Level and environmental capability limits  [priority: M · status: planned] {NEW:2026-11-14}

The PC shall acquire only mapped existing ultrasonic LEVEL and I2C environmental devices, report independent quality per channel and convert valid level to volume using commissioned geometry/dead zones. Unmapped LEVEL pins, timeout, out-of-range echo or invalid geometry shall produce unavailable volume rather than a full tank. Atmospheric humidity shall not be substituted for soil moisture; missing environmental telemetry alone shall not be declared hydraulic failure unless an approved policy depends on it.

- **Origin:** input_documents/pc.md §1; capability refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** PC-T-007 · WC-T-001 · WC-T-004 · CP-01/CP-02
- **Verify:** Planned tests: dead-zone/full/empty level, missing echo, missing I2C device and stale conversion; units/validity round-trip without invented sensor values.
- **Task:** GP-20/GP-34
- **Evidence:** —
- **Deprecated by:** —
