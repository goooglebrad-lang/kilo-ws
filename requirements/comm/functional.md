# COM — Functional Requirements (COM-F-xxx)

Scope: user-visible communications behavior — discovery and addressing of all nodes on the RS-485 bus.

### COM-F-001 — Discovery inventory + address map  [priority: M · status: planned] {CHANGED:2026-11-14}

The subsystem shall discover nodes with a role-aware HELLO sweep, resolve serial-to-address collisions, and maintain a complete inventory whose address map explicitly rejects duplicate or over-capacity nodes.

Existing list-partitioning and serialized-simulator tests do not establish
collision-safe physical enumeration. The discovery strategy shall follow the
commissioning contract in COM-T-001/COM-T-016 rather than requiring uncontrolled
simultaneous replies. Full inventory acceptance includes physical contention tests.

- **Origin:** S06
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S06 · S36
- **Verify:** SC01-SC12 · test_discovery (component references); COM-A04 (physical contention qualification pending)
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### COM-F-002 — Observable inventory confidence and communication health  [priority: M · status: planned] {NEW:2026-11-14}

The operator shall see discovered, commissioned, missing, duplicate, incompatible and unverified nodes separately, with serial, role, address, last valid response age, retry/error counters and inhibited scope. Discovery completion shall not imply commissioning or permission to water. A failed sweep shall retain the previous binding as stale, not silently delete or reassign it.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §§4-5; input_documents/vc.md identity; COM-F-001; comm/design-context.md C-01
- **Verify:** Planned acceptance COM-A01: disconnect, duplicate and replace nodes during idle and watering; verify distinct inventory states, retained historical binding, stale age and no uncommissioned actuation.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —

### COM-F-003 — Standalone diagnostic access and control ownership  [priority: M · status: planned] {NEW:2026-11-14}

The PC-only operator shall be able to inspect state, diagnostics, program, clock, configuration and logs using the same RS-485 protocol as WC operation. Read access shall not implicitly change AUTO/SLAVE mode or interrupt an autonomous program. Mutations shall require explicit authority and shall report accepted, rejected, unsupported or outcome-unknown; a diagnostic connection shall never silently become a second master alongside WC.

- **Origin:** new
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/system.md §3 Minimal; input_documents/pc.md modes/data; shared/comm/cli.h; comm/design-context.md C-02
- **Verify:** Planned acceptance COM-A02: attach passive diagnostics during AUTO, attempt mutation without authority, and attempt simultaneous WC/diagnostic transmit; verify no duplicate start, no implicit mode change and an explicit refusal or authority conflict.
- **Task:** —
- **Evidence:** —
- **Deprecated by:** —
