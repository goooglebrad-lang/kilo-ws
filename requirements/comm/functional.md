# COM — Functional Requirements (COM-F-xxx)

Scope: user-visible communications behavior — discovery and addressing of all nodes on the RS-485 bus.

### COM-F-001 — Discovery inventory + address map  [priority: M · status: implemented] {NEW}

The subsystem shall discover nodes with a role-aware HELLO sweep, resolve serial-to-address collisions, and maintain a complete inventory whose address map explicitly rejects duplicate or over-capacity nodes.

- **Origin:** S06
- **Added:** 2026-11-07 · **Changed:** —
- **Trace:** S06 · S36
- **Verify:** SC01-SC12 · test_discovery
- **Task:** —
- **Evidence:** SC01-SC12 · test_discovery
- **Deprecated by:** —
