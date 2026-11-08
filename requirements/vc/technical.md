# VC — Technical Requirements (VC-T-xxx)

Scope: valve-controller state machine, command addressing and lease enforcement, identity and operation fencing.

### VC-T-001 — Valve state machine + lease expiry  [priority: M · status: implemented] {NEW}

The VC shall run a single-valve state machine (OFF/IDLE/OPENING/OPEN/CLOSING plus latched FAULT) that de-energizes on lease expiry, accepts absolute-extension renewal idempotently, and treats exact-boundary expiry as winning.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S11
- **Verify:** test_vc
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
