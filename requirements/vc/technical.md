# VC — Technical Requirements (VC-T-xxx)

Scope: valve-controller state machine, command addressing and lease enforcement, identity and operation fencing.

### VC-T-001 — Valve state machine + lease expiry  [priority: M · status: implemented] {NEW}

The VC shall run a single-valve state machine (OFF/IDLE/OPENING/OPEN/CLOSING plus latched FAULT) that de-energizes on lease expiry, accepts absolute-extension renewal idempotently, and treats exact-boundary expiry as winning.

In headless link-loss regressions the local VC shall continue stepping, retain its
accepted lease expiry without disconnected renewal, and de-energize on expiry
even when WC commands and feedback are suppressed. Reconnect shall not reopen the
interrupted dose. Electrical de-energization shall not imply physical closure.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** 2026-12-03
- **Trace:** S11
- **Verify:** test_vc; test_scenario (active-VC-loss lease-expiry/no-restart regression); SC074 (headless de-energization/no-restart, not wire/physical qualification)
- **Task:** —
- **Evidence:** test_vc
- **Deprecated by:** —

### VC-T-002 — Addressed command gate + stale-renewal rejection  [priority: M · status: implemented] {NEW}

The VC shall accept only commands addressed to its own address and shall reject stale renewal commands that cannot extend the current lease.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S11 · GP-14
- **Verify:** test_vc
- **Task:** —
- **Evidence:** test_vc
- **Deprecated by:** —

### VC-T-003 — Two-slot identity + per-boot counters  [priority: M · status: implemented] {NEW}

The VC shall persist a two-slot identity committed once per boot and maintain per-boot counters, resolving a 16-byte flash identity record with a compile-time fallback.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S11 · S36
- **Verify:** test_node_identity
- **Task:** —
- **Evidence:** test_node_identity
- **Deprecated by:** —

### VC-T-004 — Operation fencing + observable command results  [priority: M · status: planned] {NEW}

The VC shall apply operation-ID fencing to commands, cache duplicate responses within the node boundary, and emit explicit ACK/NACK command results carrying meter quality and boot/session context.

- **Origin:** GP-14
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** GP-14 · F01
- **Verify:** GS-08
- **Task:** GP-14
- **Evidence:** —
- **Deprecated by:** —

## Source Expansion (2026-11-14)

Source obligations are distinguished from proposed refinements in Origin/Trace.
All additions are planned; proposed policies require approval, and physical claims
require the circuit/bench evidence listed in [design-context.md](design-context.md).

### VC-T-005 — Electrical observation is not valve position  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall acquire PA0 switched-valve voltage and PA12 input supply using verified divider calibration, range, settling and ADC quality; compare them with the commanded PA11 drive using commissioned on/off bands; and record inconsistent, invalid or unavailable evidence separately. No target status or adapter shall manufacture a position/current/flow observation. A low switched voltage while off supports de-energization only, not proof of mechanical closure, watertight isolation or absence of gravity/siphon flow.

- **Origin:** input_documents/vc.md §§1,3; fixed-hardware qualification
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-F-001 · VC-F-004 · CP-01/CP-05/CP-11
- **Verify:** Planned ADC fixtures plus bench mapping of each detectable electrical fault; physically jammed valve with normal voltage must not produce a fabricated position result.
- **Task:** GP-21/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-T-006 — Soil power sequencing and sensor acquisition  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall sequence the existing PA6 soil-sensor supply, wait a commissioned warm-up/settling interval and sample PA7 with raw range/quality metadata; off-state/parasitic-voltage checks shall be evaluated only against a validated electrical procedure. PA5 light and DS18B20 temperature shall have independent sampling/freshness/fault state. The DS18B20 driver shall implement 1-Wire addressing, conversion readiness and integrity checks using the verified existing interface, not treat it as an ordinary UART text sensor.

- **Origin:** input_documents/vc.md §§1-3; acquisition refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** WC-T-001 · CP-01/CP-09 · design-context.md VC-C02
- **Verify:** Planned tests: sample before warm-up, parasite voltage, short/open input, bad DS18B20 integrity, conversion timeout and light saturation; invalid channels never become moisture-policy evidence.
- **Task:** GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-T-007 — Bounded energization and reset safety  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall start with its valve output de-energized, require valid addressed current-session authority before energizing and enforce local maximum energization/lease deadlines independent of RS-485 availability or sensor conversion. STOP, expiry, reset and applicable supply/emergency faults shall win over simultaneous OPEN/RENEW. A duplicate transaction shall preserve its original accepted expiry rather than extend runtime. Reboot shall invalidate pending callbacks and old command context; the mechanical consequence of power loss remains subject to verification of the existing valve.

- **Origin:** input_documents/vc.md §2; refinement of VC-T-001/VC-T-004
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-T-001 · VC-T-002 · VC-T-004 · CP-05/CP-11/CP-14
- **Verify:** Planned exact-boundary timer tests, delayed duplicate OPEN, UART blocked, reset while energized and power brownout; output off within approved target CP-11 bound.
- **Task:** GP-14/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-T-008 — Identity integrity and replacement fencing  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall persist serial/address with explicit version, integrity and recoverable publication on existing flash, distinguish immutable identity from mutable routing, and reject invalid/reserved addresses. An absent/corrupt identity or nonunique compile-time fallback shall not constitute a commissioned unique device. Address reassignment shall require a validated serial-targeted provisioning procedure with outputs off; interrupted provisioning shall recover a valid previous identity or remain explicitly uncommissioned. Flash erase/program frequency shall fit the measured lifetime budget, not write on every sensor sample or command.

- **Origin:** input_documents/vc.md §2; identity refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-T-003 · VC-T-004 · CP-01/CP-14 · docs/STORAGE.md
- **Verify:** Planned blank, torn, duplicate-serial/address and interrupted-provisioning tests; no wrong node energizes; exact erase geometry/endurance ledger required before deployment.
- **Task:** GP-14/GP-17/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-T-009 — Diagnostic cadence and event counters  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall run supply/light/temperature checks at their acquisition cadence, soil short/parasitic checks at startup and on self-test request where detectable, and validated coil-drive checks before/during energization as supported by the fixed circuit. It shall count communication errors, valve activations and energized duration with documented rollover/reset semantics and expose current faults separately from diagnostic history. Long-term per-serial resource history shall remain WC-owned; VC-local durability shall not be assumed beyond its approved flash budget.

- **Origin:** input_documents/vc.md §2; input_documents/wc.md §3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-F-004 · WC-F-010 · VC-T-003 · CP-11/CP-16
- **Verify:** Planned cadence/counter tests, reset during open interval and invalid-sensor precheck; report unsupported pre-energization coil discrimination rather than pass.
- **Task:** GP-21/GP-34
- **Evidence:** —
- **Deprecated by:** —
